#include "core/folder_tree.h"

#include <algorithm>
#include <unordered_map>

#include "core/text.h"

namespace usnlens {

std::vector<TreeNode> BuildFolderTree(const Journal& j) {
  std::vector<TreeNode> nodes(1);
  std::unordered_map<std::string, uint32_t> byLowerPath;  // full lowercase path -> node

  auto child = [&](uint32_t parent, const std::string& name, const std::string& path) {
    const std::string key = LowerUtf8(path);
    auto it = byLowerPath.find(key);
    if (it != byLowerPath.end()) return it->second;
    const auto idx = static_cast<uint32_t>(nodes.size());
    TreeNode n;
    n.name = name;
    n.path = path;
    n.parent = parent;
    nodes.push_back(std::move(n));
    nodes[parent].children.push_back(idx);
    byLowerPath.emplace(key, idx);
    return idx;
  };

  uint32_t unknownBucket = 0;
  for (const Folder& f : j.folders) {
    if (f.records == 0) continue;
    if (f.source == PathSource::Unknown || f.path.empty()) {
      if (!unknownBucket) {
        unknownBucket = static_cast<uint32_t>(nodes.size());
        TreeNode n;
        n.unknownGroup = true;
        n.parent = 0;
        nodes.push_back(std::move(n));
        nodes[0].children.push_back(unknownBucket);
      }
      nodes[unknownBucket].own += f.records;
      continue;
    }
    // Walk "C:\a\b" as "C:\" -> "a" -> "b".
    uint32_t cur = 0;
    std::string soFar;
    size_t start = 0;
    const std::string& p = f.path;
    while (start <= p.size()) {
      size_t end = p.find('\\', start);
      if (end == std::string::npos) end = p.size();
      std::string part = p.substr(start, end - start);
      if (!part.empty()) {
        if (soFar.empty() && part.size() == 2 && part[1] == ':') part += '\\';  // drive root
        soFar = soFar.empty() ? part : JoinPath(soFar, part);
        cur = child(cur, part, soFar);
      }
      start = end + 1;
    }
    if (cur) nodes[cur].own += f.records;
  }

  // Children sorted by name; totals accumulated bottom-up (children always have larger
  // indices than their parent, so one reverse pass is enough).
  for (auto& n : nodes) {
    std::sort(n.children.begin(), n.children.end(), [&](uint32_t a, uint32_t b) {
      if (nodes[a].unknownGroup != nodes[b].unknownGroup) return nodes[b].unknownGroup;
      return LowerUtf8(nodes[a].name) < LowerUtf8(nodes[b].name);
    });
  }
  for (auto& n : nodes) n.total = n.own;
  for (size_t i = nodes.size() - 1; i > 0; --i) nodes[nodes[i].parent].total += nodes[i].total;
  return nodes;
}

}  // namespace usnlens
