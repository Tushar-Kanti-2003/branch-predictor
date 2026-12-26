#include "predictor.h"

class TournamentPredictor : public BranchPredictor {
  // Keep the original predictor configuration and storage footprint.
  static constexpr unsigned L_IDX = 11;
  static constexpr unsigned L_LEN = 11;
  static constexpr unsigned G_IDX = 13;
  static constexpr unsigned C_IDX = 13;

  Table lhist_{1ull << L_IDX, L_LEN, 0, Unsigned, "local histories"};
  Table lctr_{1ull << L_LEN, 2, 1, Unsigned, "local counters"};
  Table gctr_{1ull << G_IDX, 2, 1, Unsigned, "global counters"};
  Table choose_{1ull << C_IDX, 2, 1, Unsigned, "chooser counters"};
  Register ghist_{G_IDX, 0, Unsigned, "global history"};

  // Fold the address in the same way for each of the predictor tables.
  uint64_t folded_pc(uint64_t pc) {
    const uint64_t upper_part = pc >> 2;
    return pc ^ upper_part;
  }

  uint64_t make_mask(unsigned width) {
    return (1ull << width) - 1;
  }

  uint64_t local_history_slot(uint64_t folded) {
    return folded & make_mask(L_IDX);
  }

  uint64_t local_counter_slot(uint64_t history_value) {
    return history_value;
  }

  uint64_t global_counter_slot(uint64_t folded) {
    const uint64_t history_bits = (uint64_t)ghist_.get();
    const uint64_t mixed_index = folded ^ history_bits;
    return mixed_index & make_mask(G_IDX);
  }

  uint64_t chooser_slot(uint64_t folded) {
    return folded & make_mask(C_IDX);
  }

  // Resolve all table locations before reading predictions or updating state.
  void find_rows(uint64_t pc,
                 uint64_t &history_row,
                 uint64_t &local_row,
                 uint64_t &global_row,
                 uint64_t &chooser_row) {
    const uint64_t folded = folded_pc(pc);

    history_row = local_history_slot(folded);
    const uint64_t saved_local_history = (uint64_t)lhist_.get(history_row);
    local_row = local_counter_slot(saved_local_history);

    global_row = global_counter_slot(folded);
    chooser_row = chooser_slot(folded);
  }

  bool local_says_taken(uint64_t row) {
    const uint64_t counter_value = (uint64_t)lctr_.get(row);
    return counter_value >= 2;
  }

  bool global_says_taken(uint64_t row) {
    const uint64_t counter_value = (uint64_t)gctr_.get(row);
    return counter_value >= 2;
  }

  bool chooser_selects_global(uint64_t row) {
    const uint64_t chooser_value = (uint64_t)choose_.get(row);
    return chooser_value >= 2;
  }

  bool combine_predictions(uint64_t chooser_row,
                           bool local_prediction,
                           bool global_prediction) {
    if (chooser_selects_global(chooser_row)) {
      return global_prediction;
    }
    return local_prediction;
  }

  void train_counter(Table &counter_table, uint64_t row, bool taken) {
    if (taken) {
      counter_table.inc(row);
      return;
    }
    counter_table.dec(row);
  }

  // The chooser learns only when its two component predictors disagree.
  void train_chooser(uint64_t row,
                     bool local_prediction,
                     bool global_prediction,
                     bool actual_outcome) {
    const bool predictors_disagree = (local_prediction != global_prediction);
    if (!predictors_disagree) {
      return;
    }

    if (global_prediction == actual_outcome) {
      choose_.inc(row);
    } else {
      choose_.dec(row);
    }
  }

  void train_component_counters(uint64_t local_row,
                                uint64_t global_row,
                                bool actual_outcome) {
    train_counter(lctr_, local_row, actual_outcome);
    train_counter(gctr_, global_row, actual_outcome);
  }

  void record_local_outcome(uint64_t history_row, bool actual_outcome) {
    const uint64_t history_mask = make_mask(L_LEN);
    const uint64_t old_history = (uint64_t)lhist_.get(history_row);
    const uint64_t incoming_bit = actual_outcome ? 1ull : 0ull;
    const uint64_t shifted_history = (old_history << 1) | incoming_bit;
    lhist_.set(history_row, shifted_history & history_mask);
  }

  void record_global_outcome(bool actual_outcome) {
    ghist_.shiftIn(actual_outcome);
  }

 public:
  bool predict(uint64_t pc) override {
    uint64_t history_row = 0;
    uint64_t local_row = 0;
    uint64_t global_row = 0;
    uint64_t chooser_row = 0;

    find_rows(pc, history_row, local_row, global_row, chooser_row);

    const bool local_prediction = local_says_taken(local_row);
    const bool global_prediction = global_says_taken(global_row);

    return combine_predictions(chooser_row,
                               local_prediction,
                               global_prediction);
  }

  void update(uint64_t pc, bool taken) override {
    uint64_t history_row = 0;
    uint64_t local_row = 0;
    uint64_t global_row = 0;
    uint64_t chooser_row = 0;

    // Read both component predictions before changing any predictor state.
    find_rows(pc, history_row, local_row, global_row, chooser_row);
    const bool local_prediction = local_says_taken(local_row);
    const bool global_prediction = global_says_taken(global_row);

    train_chooser(chooser_row,
                  local_prediction,
                  global_prediction,
                  taken);

    train_component_counters(local_row, global_row, taken);
    record_local_outcome(history_row, taken);
    record_global_outcome(taken);
  }
};

REGISTER_PREDICTOR("tournament", TournamentPredictor);
