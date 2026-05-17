#include "ondisk_internal.h"

namespace apfs_poc {
namespace { using namespace ondisk_internal; }

auto run_slurp_fsroot_leaf_harvest(SlurpFsrootLeafHarvestInput const &input,
                                   SlurpFsrootLeafHarvestProgressCallback const *progress_callback) -> JsonValue {
    return run_slurp_fsroot_leaf_harvest_impl(input, progress_callback);
}

auto run_slurp_fsroot_index_build(SlurpFsrootLeafHarvestInput const &input,
                                  SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
                                  std::string const &index_artifact_path) -> JsonValue {
    return run_slurp_fsroot_index_build_impl(input, progress_callback, index_artifact_path);
}

auto run_slurp_fsroot_leaf_harvest_from_index(JsonValue const &index,
                                              SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue {
    return run_slurp_fsroot_leaf_harvest_from_index_impl(index, progress_callback);
}

auto run_slurp_fsroot_leaf_provenance(SlurpFsrootLeafHarvestInput const &input,
                                      SlurpFsrootLeafHarvestProgressCallback const *progress_callback) -> JsonValue {
    return run_slurp_fsroot_leaf_provenance_impl(input, progress_callback);
}

auto run_slurp_fsroot_leaf_provenance_from_index(JsonValue const &index,
                                                 SlurpFsrootLeafHarvestProgressCallback const *progress_callback)
    -> JsonValue {
    return run_slurp_fsroot_leaf_provenance_from_index_impl(index, progress_callback);
}

auto run_slurp_fsroot_current_view(SlurpFsrootLeafHarvestInput const &input,
                                   SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
                                   std::optional<std::chrono::seconds> timeout,
                                   SlurpCurrentViewLimits limits) -> JsonValue {
    return run_slurp_fsroot_current_view_impl(input, progress_callback, timeout, limits);
}

auto run_slurp_fsroot_current_view_from_index(JsonValue const &index,
                                              SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
                                              std::optional<std::chrono::seconds> timeout,
                                              SlurpCurrentViewLimits limits)
    -> JsonValue {
    return run_slurp_fsroot_current_view_from_index_impl(index, progress_callback, timeout, limits);
}

auto slurp_fsroot_index_matches_source(JsonValue const &index,
                                       SlurpFsrootLeafHarvestInput const &input,
                                       std::string &error) -> bool {
    return slurp_fsroot_index_matches_source_impl(index, input, error);
}

auto run_slurp_fsroot_private_namespace_study_from_index(
    JsonValue const &index,
    SlurpFsrootLeafHarvestProgressCallback const *progress_callback,
    SlurpCurrentViewLimits limits) -> JsonValue {
    return run_slurp_fsroot_private_namespace_study_from_index_impl(index, progress_callback, limits);
}


}  // namespace apfs_poc
