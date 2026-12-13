// Folder tree built from the folders mentioned in the journal (the "browse by folder" view).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/journal.h"

namespace usnlens {

struct TreeNode {
  std::string name;       // one path component, e.g. "Downloads" (drive roots: "C:\")
  std::string path;       // full path, usable as Filter::folder
  uint32_t parent = 0;
  std::vector<uint32_t> children;  // sorted case-insensitively by name
  uint32_t own = 0;    // records directly in this folder
  uint32_t total = 0;  // records in this folder and everything below it
  bool unknownGroup = false;  // the bucket for folders whose location is unknown
};

// nodes[0] is an invisible root; its children are drive roots, "<?>" (reconstructed paths
// whose top is unknown) and, if needed, the unknown-folders bucket.
std::vector<TreeNode> BuildFolderTree(const Journal& j);

}  // namespace usnlens
