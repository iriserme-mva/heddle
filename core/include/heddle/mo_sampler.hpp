// Sampling primitives for the match family (docs/MATCH_FAMILY.md R6/R7
// tooling): seeded, cross-platform deterministic stratified / low-discrepancy
// draws used for multi-start inits and sampling-rank significance.
// Pure C++17, no dependencies.
#pragma once

#include <utility>
#include <vector>

namespace heddle {
namespace mo {

// Latin hypercube in [0,1)^dims: n points; each dimension is a permutation of
// n stratified samples (exactly one point per 1/n stratum per dimension).
// Deterministic given (n, dims, seed): mt19937 raw words mapped to [0,1)
// (cross-platform stable, unlike distribution-internal mappings).
std::vector<std::vector<double>> latinHypercube(int n, int dims, unsigned seed);

// Halton low-discrepancy sequence in [0,1)^dims, bases (2,3,5,7,11,...).
// The series starts at i=1 (the all-zero corner never appears); the first
// `skip` additional series terms are dropped when skip>0 (warm starts).
// Deterministic.
std::vector<std::vector<double>> halton(int n, int dims, int skip = 0);

// Affine-map unit-cube points onto per-dimension [lo,hi] bounds (in place
// semantics: takes by value, returns nothing - mutate the caller's copy).
void scaleToBounds(std::vector<std::vector<double>>& pts,
                   const std::vector<std::pair<double, double>>& bounds);

} // namespace mo
} // namespace heddle