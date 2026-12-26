#include "predictor.h"

class MyPredictor : public BranchPredictor
{
  static constexpr unsigned B_BITS = 14;
  static constexpr unsigned G_BITS = 13;
  static constexpr unsigned H_LEN = 8;
  static constexpr unsigned C_BITS = 11;
  static constexpr unsigned P_BITS = 8;
  static constexpr unsigned P_TAG = 10;
  static constexpr unsigned P_CNT = 10;
  static constexpr int MAX_CNT = (1 << P_CNT) - 1;
  Table bim_{1ull << B_BITS, 2, 1, Unsigned, "bimodal counters"};
  Table gctr_{1ull << G_BITS, 2, 1, Unsigned, "gshare counters"};
  Register ghist_{H_LEN, 0, Unsigned, "global history"};
  Table choose_{1ull << C_BITS, 2, 1, Unsigned, "chooser counters"};
  Table ptag_{1ull << P_BITS, P_TAG, 0, Unsigned, "loop tag"};
  Table ptrip_{1ull << P_BITS, P_CNT, 0, Unsigned, "loop trip count"};
  Table pcnt_{1ull << P_BITS, P_CNT, 0, Unsigned, "loop current count"};
  Table pconf_{1ull << P_BITS, 2, 0, Unsigned, "loop confidence"};
  Table pdir_{1ull << P_BITS, 1, 0, Unsigned, "loop direction"};

  uint64_t foldedPc(uint64_t pc) const
  {
    const uint64_t shifted = pc >> 2;
    return pc ^ shifted;
  }

  uint64_t tableIndex(uint64_t pc, unsigned width) const
  {
    const uint64_t mask = (1ull << width) - 1;
    const uint64_t folded = foldedPc(pc);
    return folded & mask;
  }

  uint64_t loopTag(uint64_t pc) const
  {
    const uint64_t folded = foldedPc(pc);
    const uint64_t shiftedTag = folded >> P_BITS;
    const uint64_t tagMask = (1ull << P_TAG) - 1;
    return shiftedTag & tagMask;
  }

  uint64_t bimodalIndex(uint64_t pc) const
  {
    return tableIndex(pc, B_BITS);
  }

  uint64_t globalIndex(uint64_t pc)
  {
    const uint64_t history = static_cast<uint64_t>(ghist_.get());
    const uint64_t pcPart = tableIndex(pc, G_BITS);
    return pcPart ^ history;
  }

  uint64_t chooserIndex(uint64_t pc) const
  {
    return tableIndex(pc, C_BITS);
  }

  uint64_t loopIndex(uint64_t pc) const
  {
    return tableIndex(pc, P_BITS);
  }

  bool bimodalVote(uint64_t pc)
  {
    const uint64_t entry = bimodalIndex(pc);
    return bim_.get(entry) >= 2;
  }

  bool globalVote(uint64_t pc)
  {
    const uint64_t entry = globalIndex(pc);
    return gctr_.get(entry) >= 2;
  }

  void readComponentVotes(uint64_t pc, bool &bimodal, bool &global)
  {
    bimodal = bimodalVote(pc);
    global = globalVote(pc);
  }

  bool chooseComponent(uint64_t pc, bool bimodal, bool global)
  {
    const uint64_t entry = chooserIndex(pc);
    const bool preferGlobal = choose_.get(entry) >= 2;
    return preferGlobal ? global : bimodal;
  }

  bool loopEntryMatches(uint64_t entry, uint64_t pc)
  {
    const uint64_t storedTag = static_cast<uint64_t>(ptag_.get(entry));
    const uint64_t requestedTag = loopTag(pc);
    return storedTag == requestedTag;
  }

  bool loopEntryIsConfident(uint64_t entry)
  {
    return pconf_.get(entry) >= 3;
  }

  bool loopPrediction(uint64_t pc, bool &prediction)
  {
    const uint64_t entry = loopIndex(pc);
    const bool correctEntry = loopEntryMatches(entry, pc);
    const bool confidentEntry = loopEntryIsConfident(entry);

    if (!correctEntry || !confidentEntry)
    {
      return false;
    }

    const bool repeatingDirection = pdir_.get(entry) == 1;
    const bool reachedTripBoundary = pcnt_.get(entry) == ptrip_.get(entry);

    if (reachedTripBoundary)
    {
      prediction = !repeatingDirection;
    }
    else
    {
      prediction = repeatingDirection;
    }

    return true;
  }

  void trainCounter(Table &table, uint64_t entry, bool taken)
  {
    if (taken)
    {
      table.inc(entry);
    }
    else
    {
      table.dec(entry);
    }
  }

  void initializeLoopEntry(uint64_t entry, uint64_t pc, bool taken)
  {
    ptag_.set(entry, loopTag(pc));
    pdir_.set(entry, taken ? 0 : 1);
    ptrip_.set(entry, 0);
    pcnt_.set(entry, 0);
  }

  void learnExistingLoopEntry(uint64_t entry, bool taken)
  {
    const bool repeatingDirection = pdir_.get(entry) == 1;
    const int currentCount = static_cast<int>(pcnt_.get(entry));
    const int knownTripCount = static_cast<int>(ptrip_.get(entry));

    if (taken == repeatingDirection)
    {
      if (currentCount == knownTripCount)
      {
        pconf_.set(entry, 0);
      }

      if (currentCount == MAX_CNT)
      {
        pconf_.set(entry, 0);
        pcnt_.set(entry, 0);
      }
      else
      {
        pcnt_.set(entry, currentCount + 1);
      }
      return;
    }

    if (currentCount == 0)
    {
      pdir_.set(entry, taken ? 1 : 0);
      pcnt_.set(entry, 1);
      ptrip_.set(entry, 0);
      pconf_.set(entry, 0);
      return;
    }

    const bool observedKnownTrip =
        (currentCount == knownTripCount) && (knownTripCount > 0);

    if (observedKnownTrip)
    {
      pconf_.inc(entry);
    }
    else
    {
      ptrip_.set(entry, currentCount);
      pconf_.set(entry, 0);
    }

    pcnt_.set(entry, 0);
  }

  void learnLoop(uint64_t pc, bool taken, bool missed)
  {
    const uint64_t entry = loopIndex(pc);
    const bool matchingTag = loopEntryMatches(entry, pc);

    if (!matchingTag)
    {
      const bool availableForReplacement = (pconf_.get(entry) == 0);
      if (missed && availableForReplacement)
      {
        initializeLoopEntry(entry, pc, taken);
      }
      return;
    }

    learnExistingLoopEntry(entry, taken);
  }

public:
  bool predict(uint64_t pc) override
  {
    bool bimodalPrediction = false;
    bool globalPrediction = false;
    readComponentVotes(pc, bimodalPrediction, globalPrediction);

    const bool componentPrediction =
        chooseComponent(pc, bimodalPrediction, globalPrediction);

    bool loopPredictionValue = false;
    const bool loopCanPredict = loopPrediction(pc, loopPredictionValue);

    if (loopCanPredict)
    {
      return loopPredictionValue;
    }

    return componentPrediction;
  }

  void update(uint64_t pc, bool taken) override
  {
    bool bimodalPrediction = false;
    bool globalPrediction = false;
    readComponentVotes(pc, bimodalPrediction, globalPrediction);

    const bool selectedPrediction =
        chooseComponent(pc, bimodalPrediction, globalPrediction);

    if (bimodalPrediction != globalPrediction)
    {
      const uint64_t selectorEntry = chooserIndex(pc);
      const bool globalWasCorrect = (globalPrediction == taken);
      trainCounter(choose_, selectorEntry, globalWasCorrect);
    }

    const uint64_t bimodalEntry = bimodalIndex(pc);
    const uint64_t globalEntry = globalIndex(pc);
    trainCounter(bim_, bimodalEntry, taken);
    trainCounter(gctr_, globalEntry, taken);

    const bool componentMissed = (selectedPrediction != taken);
    learnLoop(pc, taken, componentMissed);

    ghist_.shiftIn(taken);
  }
};

REGISTER_PREDICTOR("mine", MyPredictor);
