# Branch Predictor

Five branch predictors in C++, each limited to 64 Kbit of storage, compared on accuracy and mispredictions per 1000 instructions (MPKI).

Individual project at IIT Delhi.

## Results

Average over six synthetic traces of one million branches each:

| Predictor | Storage (bits) | Accuracy (%) | MPKI |
|---|---|---|---|
| 1-bit | 65,536 | 64.79 | 70.418 |
| 2-bit bimodal | 65,536 | 71.73 | 56.550 |
| Gshare | 32,781 | 84.08 | 31.852 |
| Tournament | 59,405 | 86.73 | 26.555 |
| **Custom hybrid** | **61,704** | **88.48** | **23.049** |

## Custom design (`predictors/mine.cpp`)

- A bimodal table for branches with a stable bias.
- A gshare table with 8 bits of global history for branches that depend on each other.
- A chooser table that picks between the two.
- A 256-entry tagged loop predictor that overrides them once it is confident about a loop's trip count.

The loop predictor matters most on the `lu_cb` traces: without it, MPKI rises from 0.186 to 11.736.

## Build

The simulator (`bpsim`), storage library and traces are not mine and are not included. With them in place:

```
make
./bpsim -p mine traces/*.gz
```
