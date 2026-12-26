#include "predictor.h"

class OneBitPredictor : public BranchPredictor {
  static constexpr unsigned IDX_BITS = 16;
  static constexpr uint64_t SIZE = 1ull << IDX_BITS;
  Table last_{SIZE, 1, 1, Unsigned, "last outcome bits"};
  uint64_t idx(uint64_t pc) 
  {
    uint64_t h = pc ^ (pc >> 2);
    return h & (SIZE - 1);
  }

 public:
  bool predict(uint64_t pc) override 
  {
    uint64_t i = idx(pc);
    return last_.get(i) == 1;
  }

  void update(uint64_t pc, bool taken) override 
  {
    uint64_t i = idx(pc);
    last_.set(i, taken ? 1 : 0);
  }
};
REGISTER_PREDICTOR("onebit", OneBitPredictor);
