// Saving a scan to a .usnlens file and opening it again later (or on another PC),
// without administrator rights. The loader treats the file as untrusted input.
#pragma once
#include <istream>
#include <memory>
#include <ostream>
#include <string>

#include "core/journal.h"

namespace usnlens {

bool SaveSnapshot(std::ostream& out, const Journal& j);
// Returns nullptr and fills `error` when the data is not a valid snapshot.
std::unique_ptr<Journal> LoadSnapshot(std::istream& in, std::string* error);

bool SaveSnapshotFile(const std::wstring& path, const Journal& j, std::string* error);
std::unique_ptr<Journal> LoadSnapshotFile(const std::wstring& path, std::string* error);

}  // namespace usnlens
