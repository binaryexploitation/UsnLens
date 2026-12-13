#include <doctest/doctest.h>

#include <cstring>

#include "core/reasons.h"
#include "core/usn_parse.h"
#include "helpers.h"

using namespace usnlens;
using testutil::Rec;

namespace {
std::vector<uint8_t> Buffer(int64_t nextUsn, std::initializer_list<std::vector<uint8_t>> recs) {
  std::vector<uint8_t> b(8);
  std::memcpy(b.data(), &nextUsn, 8);
  for (auto& r : recs) b.insert(b.end(), r.begin(), r.end());
  return b;
}
}  // namespace

TEST_SUITE("parse") {
  TEST_CASE("V2 record round trip keeps every field") {
    RawRecord in = Rec(4242, 0x0001000000000123ull, 0x0005000000000005ull, L"raport final.docx",
                       reason::FileCreate | reason::Close, 3, 0x20);
    in.sourceInfo = 0x4;
    const auto bytes = BuildRecordV2(in);
    CHECK(bytes.size() % 8 == 0);
    RawRecord out;
    REQUIRE(ParseRecord(bytes, out));
    CHECK(out.majorVersion == 2);
    CHECK(out.usn == 4242);
    CHECK(out.file.lo == in.file.lo);
    CHECK(out.file.hi == 0);
    CHECK(out.parent.lo == in.parent.lo);
    CHECK(out.timestamp == in.timestamp);
    CHECK(out.reason == in.reason);
    CHECK(out.sourceInfo == 0x4);
    CHECK(out.attributes == 0x20);
    CHECK(out.name == L"raport final.docx");
  }

  TEST_CASE("V3 record keeps 128-bit file ids") {
    RawRecord in = Rec(7, 0x1111, 0x2222, L"refs.bin", reason::DataExtend);
    in.file.hi = 0xAABBCCDDull;
    in.parent.hi = 0x55ull;
    const auto bytes = BuildRecordV3(in);
    RawRecord out;
    REQUIRE(ParseRecord(bytes, out));
    CHECK(out.majorVersion == 3);
    CHECK(out.file == in.file);
    CHECK(out.parent == in.parent);
    CHECK(out.name == L"refs.bin");
  }

  TEST_CASE("non-ASCII names survive") {
    const std::wstring name = L"știțe ăîâ 日本.txt";
    RawRecord out;
    REQUIRE(ParseRecord(BuildRecordV2(Rec(1, 1, 5, name, 0)), out));
    CHECK(out.name == name);
  }

  TEST_CASE("empty name is allowed") {
    RawRecord out;
    REQUIRE(ParseRecord(BuildRecordV2(Rec(1, 1, 5, L"", reason::Close)), out));
    CHECK(out.name.empty());
  }

  TEST_CASE("malformed records are rejected") {
    auto good = BuildRecordV2(Rec(1, 2, 5, L"abc.txt", reason::FileCreate));
    RawRecord out;

    SUBCASE("shorter than the header") {
      CHECK_FALSE(ParseRecord(std::span(good).first(20), out));
    }
    SUBCASE("RecordLength larger than the bytes we have") {
      auto b = good;
      uint32_t len = static_cast<uint32_t>(b.size() + 64);
      std::memcpy(b.data(), &len, 4);
      CHECK_FALSE(ParseRecord(b, out));
    }
    SUBCASE("name runs past the end of the record") {
      auto b = good;
      uint16_t nameLen = 400;
      std::memcpy(b.data() + 56, &nameLen, 2);
      CHECK_FALSE(ParseRecord(b, out));
    }
    SUBCASE("name offset inside the fixed header") {
      auto b = good;
      uint16_t off = 10;
      std::memcpy(b.data() + 58, &off, 2);
      CHECK_FALSE(ParseRecord(b, out));
    }
    SUBCASE("odd name length") {
      auto b = good;
      uint16_t nameLen = 3;
      std::memcpy(b.data() + 56, &nameLen, 2);
      CHECK_FALSE(ParseRecord(b, out));
    }
    SUBCASE("unsupported major version (V4 range record)") {
      auto b = good;
      uint16_t v = 4;
      std::memcpy(b.data() + 4, &v, 2);
      CHECK_FALSE(ParseRecord(b, out));
    }
  }

  TEST_CASE("buffer walk: next USN, all records, stop USN") {
    const auto buf = Buffer(9000, {BuildRecordV2(Rec(100, 1, 5, L"a", reason::FileCreate)),
                                   BuildRecordV3(Rec(200, 2, 5, L"bb", reason::FileDelete)),
                                   BuildRecordV2(Rec(300, 3, 5, L"ccc", reason::Close))});
    std::vector<RawRecord> out;
    auto res = ParseReadBuffer(buf, out);
    CHECK(res.valid);
    CHECK(res.nextUsn == 9000);
    CHECK(res.added == 3);
    CHECK_FALSE(res.reachedStop);
    REQUIRE(out.size() == 3);
    CHECK(out[1].name == L"bb");
    CHECK(out[1].majorVersion == 3);

    out.clear();
    res = ParseReadBuffer(buf, out, 300);  // records at/after the snapshot are left out
    CHECK(res.added == 2);
    CHECK(res.reachedStop);
  }

  TEST_CASE("buffer walk skips unknown versions but stops on a corrupt length") {
    auto v4 = BuildRecordV2(Rec(150, 9, 5, L"range", 0));
    uint16_t four = 4;
    std::memcpy(v4.data() + 4, &four, 2);
    auto buf = Buffer(1, {BuildRecordV2(Rec(100, 1, 5, L"a", 0)), v4,
                          BuildRecordV2(Rec(200, 2, 5, L"b", 0))});
    std::vector<RawRecord> out;
    auto res = ParseReadBuffer(buf, out);
    CHECK(res.added == 2);
    CHECK(res.skipped == 1);

    // Corrupt the length of the second record: misaligned. Parsing must stop, not crash.
    auto bad = Buffer(1, {BuildRecordV2(Rec(100, 1, 5, L"a", 0)), BuildRecordV2(Rec(200, 2, 5, L"b", 0))});
    const size_t second = 8 + BuildRecordV2(Rec(100, 1, 5, L"a", 0)).size();
    uint32_t odd = 61;
    std::memcpy(bad.data() + second, &odd, 4);
    out.clear();
    res = ParseReadBuffer(bad, out);
    CHECK(res.added == 1);

    // Zero length must not loop forever.
    uint32_t zero = 0;
    std::memcpy(bad.data() + second, &zero, 4);
    out.clear();
    res = ParseReadBuffer(bad, out);
    CHECK(res.added == 1);
  }

  TEST_CASE("buffer shorter than its header is invalid; header-only buffer is empty") {
    std::vector<RawRecord> out;
    std::vector<uint8_t> tiny(4, 0);
    CHECK_FALSE(ParseReadBuffer(tiny, out).valid);
    auto headerOnly = Buffer(77, {});
    auto res = ParseReadBuffer(headerOnly, out);
    CHECK(res.valid);
    CHECK(res.nextUsn == 77);
    CHECK(res.added == 0);
  }

  TEST_CASE("truncated trailing record is ignored") {
    auto buf = Buffer(1, {BuildRecordV2(Rec(100, 1, 5, L"a", 0)), BuildRecordV2(Rec(200, 2, 5, L"bbbb", 0))});
    buf.resize(buf.size() - 8);
    std::vector<RawRecord> out;
    CHECK(ParseReadBuffer(buf, out).added == 1);
  }
}

TEST_SUITE("reasons") {
  TEST_CASE("categories of combined reasons") {
    const uint32_t r = reason::FileCreate | reason::DataExtend | reason::Close;
    const uint32_t c = CategoriesOf(r);
    CHECK((c & CategoryBit(Category::Created)) != 0);
    CHECK((c & CategoryBit(Category::Modified)) != 0);
    CHECK((c & CategoryBit(Category::Deleted)) == 0);
    CHECK((c & CategoryBit(Category::Other)) == 0);
    CHECK(CategoriesOf(reason::Close) == CategoryBit(Category::Other));
    CHECK(CategoriesOf(reason::RenameOldName) == CategoryBit(Category::Renamed));
    CHECK(CategoriesOf(reason::SecurityChange | reason::Close) == CategoryBit(Category::Metadata));
  }

  TEST_CASE("primary event picks the most important reason") {
    CHECK(PrimaryOf(reason::FileCreate | reason::FileDelete | reason::Close) == Primary::Deleted);
    CHECK(PrimaryOf(reason::FileCreate | reason::DataExtend) == Primary::Created);
    CHECK(PrimaryOf(reason::RenameOldName) == Primary::RenamedFrom);
    CHECK(PrimaryOf(reason::RenameNewName | reason::Close) == Primary::RenamedTo);
    CHECK(PrimaryOf(reason::DataOverwrite | reason::BasicInfoChange) == Primary::Modified);
    CHECK(PrimaryOf(reason::BasicInfoChange) == Primary::Metadata);
    CHECK(PrimaryOf(reason::Close) == Primary::Closed);
  }

  TEST_CASE("reason text lists every flag in order, unknown bits as hex") {
    CHECK(ReasonsToString(reason::FileCreate | reason::Close) == "File create | Close");
    CHECK(ReasonsToString(reason::DataExtend | reason::DataOverwrite) == "Data overwrite | Data extend");
    CHECK(ReasonsToString(0x08000000) == "0x08000000");
    CHECK(ReasonsToString(0) == "");
  }

  TEST_CASE("attribute letters") {
    CHECK(AttributesToString(0x10 | 0x02) == "D H");
    CHECK(AttributesToString(0) == "");
  }
}
