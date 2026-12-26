#include "predictor.h"

class GsharePredictor : public BranchPredictor 
{
  static constexpr unsigned IDX_BITS = 14;
  static constexpr unsigned HIST_BITS = 13;
  static constexpr uint64_t SIZE = 1ull << IDX_BITS;

  Table ctr_{SIZE, 2, 1, Unsigned, "2-bit counters"};
  Register hist_{HIST_BITS, 0, Unsigned, "global history"};

  uint64_t idx(uint64_t pc) 
  {
    uint64_t h = pc ^ (pc >> 2);
    uint64_t g = (uint64_t)hist_.get();
    return (h ^ g) & (SIZE - 1);
  }

 public:
  bool predict(uint64_t pc) override 
  {
    uint64_t i = idx(pc);
    return ctr_.get(i) >= 2;
  }

  void update(uint64_t pc, bool taken) override 
  {
    uint64_t i = idx(pc);
    if (taken) {
      ctr_.inc(i);
    } else {
      ctr_.dec(i);
    }
    hist_.shiftIn(taken);      
  }
};

REGISTER_PREDICTOR("gshare", GsharePredictor);
