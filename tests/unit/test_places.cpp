/**
 * @file tests/unit/test_places.cpp
 * @brief Test what a folder of pictures offers a paired device as places (src/places.cpp, fork).
 */
#include "../tests_common.h"

#include <filesystem>
#include <fstream>
#include <src/places.h>

namespace fs = std::filesystem;

namespace {
  /// A folder of its own for one test, gone afterwards.
  struct folder_t {
    fs::path dir;

    folder_t() {
      dir = fs::temp_directory_path() / ("pythia-places-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
      fs::create_directories(dir);
    }

    ~folder_t() {
      std::error_code ec;
      fs::remove_all(dir, ec);
    }

    void put(const fs::path &name, const std::string &content = "picture") const {
      fs::create_directories((dir / name).parent_path());
      std::ofstream out {dir / name, std::ios::binary};
      out << content;
    }
  };

  std::vector<std::string> ids(const nlohmann::json &answer) {
    std::vector<std::string> found;
    for (const auto &place : answer["places"]) {
      found.push_back(place["id"].get<std::string>());
    }
    return found;
  }
}  // namespace

TEST(Places, AFolderOffersItsPicturesAndNothingElse) {
  folder_t folder;
  folder.put("Crypt room.jpg", "0123456789");
  folder.put("Crypt room.card.jpg");
  folder.put("beach.PNG");
  folder.put("Altus.heic");
  folder.put("notes.txt");
  folder.put("movie.mp4");
  folder.put(".hidden.jpg");
  folder.put("empty.jpg", "");
  folder.put("inner/deeper.jpg");

  const auto answer = places::list(folder.dir);
  // By name, whatever the case of its first letter; the card is not a place of its own.
  EXPECT_EQ(ids(answer), (std::vector<std::string> {"Altus.heic", "beach.PNG", "Crypt room.jpg"}));

  const auto &crypt = answer["places"][2];
  EXPECT_EQ(crypt["name"], "Crypt room");
  EXPECT_EQ(crypt["bytes"], 10);
  EXPECT_EQ(crypt["card"], true);
  EXPECT_GT(crypt["modified"].get<std::int64_t>(), 1'600'000'000);
  EXPECT_EQ(answer["places"][1]["card"], false);
  EXPECT_FALSE(answer["folder"].get<std::string>().empty());
}

TEST(Places, AFileIsOnlyEverOneTheListNamed) {
  folder_t folder;
  folder.put("Crypt room.jpg");
  folder.put("Crypt room.card.jpg");
  folder.put("beach.png");
  folder.put("notes.txt");
  folder.put("inner/deeper.jpg");
  // Beside the folder, where a name with ".." in it would point.
  const auto outside = folder.dir.parent_path() / (folder.dir.filename().string() + "-outside.jpg");
  {
    std::ofstream out {outside, std::ios::binary};
    out << "outside";
  }

  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "picture"), std::optional {folder.dir / "Crypt room.jpg"});
  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "card"), std::optional {folder.dir / "Crypt room.card.jpg"});
  // No card beside this one.
  EXPECT_EQ(places::file(folder.dir, "beach.png", "card"), std::nullopt);

  // Not places: another kind of file, the card by its own name, a folder further in.
  EXPECT_EQ(places::file(folder.dir, "notes.txt", "picture"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "Crypt room.card.jpg", "picture"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "inner/deeper.jpg", "picture"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "inner\\deeper.jpg", "picture"), std::nullopt);

  // Not in the folder at all, however it is spelled.
  const auto name = outside.filename().string();
  EXPECT_EQ(places::file(folder.dir, "../" + name, "picture"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "..\\" + name, "picture"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, outside.string(), "picture"), std::nullopt);

  // A name is matched as the list wrote it, and a part is one of the known ones.
  EXPECT_EQ(places::file(folder.dir, "crypt room.jpg", "picture"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "", "picture"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "anything"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "../notes"), std::nullopt);

  std::error_code ec;
  fs::remove(outside, ec);
}

TEST(Places, APlaceHasItsParts) {
  folder_t folder;
  folder.put("Crypt room.jpg");
  folder.put("Crypt room.card.jpg");
  folder.put("Crypt room.depth.png", "0123456789");
  folder.put("Crypt room.motion.mp4", "film");
  folder.put("Crypt room.motion.json", "{}");
  folder.put("Crypt room.motion.txt", "not a part");
  folder.put("beach.png");
  folder.put("beach.motion.mp4", "");      // empty: not a part

  // Parts of a kind this program has no name for: found by how they are called.
  folder.put("Crypt room.scan.bin", "surface");
  folder.put("Crypt room.scan-picture.jpg", "picture of the surface");
  folder.put("Crypt room.Bad Name.bin", "x");
  folder.put("Crypt room.notes.txt", "x");

  const auto answer = places::list(folder.dir);
  // Neither a film nor a picture named after a place is a place of its own.
  EXPECT_EQ(ids(answer), (std::vector<std::string> {"beach.png", "Crypt room.jpg"}));
  const auto &crypt = answer["places"][1]["parts"];
  EXPECT_EQ(crypt.size(), 6);
  EXPECT_EQ(crypt["scan"]["bytes"], 7);
  EXPECT_TRUE(crypt.contains("scan-picture"));
  EXPECT_EQ(crypt["depth"]["bytes"], 10);
  EXPECT_GT(crypt["motion"]["modified"].get<std::int64_t>(), 1'600'000'000);
  EXPECT_TRUE(crypt.contains("card"));
  EXPECT_TRUE(crypt.contains("motion-map"));
  EXPECT_TRUE(answer["places"][0]["parts"].empty());

  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "depth"), std::optional {folder.dir / "Crypt room.depth.png"});
  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "motion"), std::optional {folder.dir / "Crypt room.motion.mp4"});
  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "motion-map"), std::optional {folder.dir / "Crypt room.motion.json"});
  EXPECT_EQ(places::file(folder.dir, "beach.png", "motion"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "beach.png", "depth"), std::nullopt);
  // A film cannot be asked for as if it were a place, nor can a part that is a picture.
  EXPECT_EQ(places::file(folder.dir, "Crypt room.motion.mp4", "picture"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "Crypt room.depth.png", "picture"), std::nullopt);

  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "scan"), std::optional {folder.dir / "Crypt room.scan.bin"});
  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "scan-picture"), std::optional {folder.dir / "Crypt room.scan-picture.jpg"});
  // Not parts: a name with a capital or a space, an ending no part may have, a name made up.
  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "Bad Name"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "notes"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "nothing"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "Crypt room.jpg", "depth.png"), std::nullopt);
}

TEST(Places, NoFolderOffersNothing) {
  const auto missing = fs::temp_directory_path() / "pythia-places-test-not-there";
  EXPECT_TRUE(places::list(missing)["places"].empty());
  EXPECT_EQ(places::file(missing, "Crypt room.jpg", "picture"), std::nullopt);
}

TEST(Places, OnlyPicturesHaveAType) {
  EXPECT_EQ(places::content_type("a.jpg"), "image/jpeg");
  EXPECT_EQ(places::content_type("a.JPEG"), "image/jpeg");
  EXPECT_EQ(places::content_type("a.png"), "image/png");
  EXPECT_EQ(places::content_type("a.heic"), "image/heic");
  EXPECT_EQ(places::content_type("a.exe"), "");
  EXPECT_EQ(places::content_type("jpg"), "");
  // A part can be a film or a list; neither is a picture.
  EXPECT_EQ(places::content_type("a.mp4"), "video/mp4");
  EXPECT_EQ(places::content_type("a.json"), "application/json");
  EXPECT_EQ(places::content_type("a.bin"), "application/octet-stream");
  EXPECT_TRUE(places::is_picture("a.jpeg"));
  EXPECT_FALSE(places::is_picture("a.mp4"));
  EXPECT_FALSE(places::is_picture("a.json"));
}

// ---- Changing the folder, for the PC's owner (the web console's Places page) ----

TEST(Places, ANameIsAFileNameWithoutADot) {
  EXPECT_TRUE(places::is_name("Crypt room"));
  EXPECT_TRUE(places::is_name("Sal\xc3\xb3n dorado"));
  EXPECT_TRUE(places::is_name(std::string(80, 'a')));
  // A dot would make it read as another place's part.
  EXPECT_FALSE(places::is_name("Crypt.room"));
  EXPECT_FALSE(places::is_name("a/b"));
  EXPECT_FALSE(places::is_name("a\\b"));
  EXPECT_FALSE(places::is_name("a:b"));
  EXPECT_FALSE(places::is_name("a*b"));
  EXPECT_FALSE(places::is_name(""));
  EXPECT_FALSE(places::is_name(" a"));
  EXPECT_FALSE(places::is_name("a "));
  EXPECT_FALSE(places::is_name("a\nb"));
  EXPECT_FALSE(places::is_name(std::string(81, 'a')));
}

TEST(Places, AddingNeverWritesOverWhatIsThere) {
  folder_t folder;
  EXPECT_EQ(places::add(folder.dir, "Beach", "JPG", "picture", "picture-bytes"), "");
  EXPECT_TRUE(fs::exists(folder.dir / "Beach.jpg"));
  EXPECT_FALSE(fs::exists(folder.dir / "Beach.jpg.part"));
  EXPECT_EQ(ids(places::list(folder.dir)), (std::vector<std::string> {"Beach.jpg"}));

  // The same name again, in other letters and another kind of picture: refused, the first as it was.
  EXPECT_NE(places::add(folder.dir, "beach", "png", "picture", "other"), "");
  EXPECT_FALSE(fs::exists(folder.dir / "beach.png"));
  EXPECT_EQ(fs::file_size(folder.dir / "Beach.jpg"), 13u);

  EXPECT_NE(places::add(folder.dir, "a.b", "jpg", "picture", "x"), "");
  EXPECT_NE(places::add(folder.dir, "..\\x", "jpg", "picture", "x"), "");
  EXPECT_NE(places::add(folder.dir, "Film", "mp4", "picture", "x"), "");
  EXPECT_NE(places::add(folder.dir, "Program", "exe", "picture", "x"), "");
  EXPECT_NE(places::add(folder.dir, "Nothing", "jpg", "picture", ""), "");

  // A small picture only for a place that is there; no other part comes this way.
  EXPECT_NE(places::add(folder.dir, "Nowhere", "jpg", "card", "c"), "");
  EXPECT_EQ(places::add(folder.dir, "Beach", "jpg", "card", "card"), "");
  EXPECT_TRUE(places::list(folder.dir)["places"][0]["card"].get<bool>());
  EXPECT_NE(places::add(folder.dir, "Beach", "bin", "scan", "x"), "");
}

TEST(Places, RenamingTakesEveryPartAlong) {
  folder_t folder;
  folder.put("Beach.jpg");
  folder.put("Beach.card.jpg");
  folder.put("Beach.depth.png");
  folder.put("Beach.scan.bin");
  folder.put("Beach.scan-picture-2.jpg");
  folder.put("Beach.motion.mp4");
  folder.put("Beachfront.jpg", "another place whose name begins the same");

  EXPECT_EQ(places::rename(folder.dir, "Beach.jpg", "Shore"), "");
  for (const auto *name : {"Shore.jpg", "Shore.card.jpg", "Shore.depth.png", "Shore.scan.bin", "Shore.scan-picture-2.jpg", "Shore.motion.mp4", "Beachfront.jpg"}) {
    EXPECT_TRUE(fs::exists(folder.dir / name)) << name;
  }
  EXPECT_FALSE(fs::exists(folder.dir / "Beach.jpg"));
  EXPECT_FALSE(fs::exists(folder.dir / "Beach.scan.bin"));
  EXPECT_EQ(ids(places::list(folder.dir)), (std::vector<std::string> {"Beachfront.jpg", "Shore.jpg"}));
  EXPECT_EQ(places::list(folder.dir)["places"][1]["parts"].size(), 5u);

  EXPECT_NE(places::rename(folder.dir, "Shore.jpg", "beachfront"), "");
  EXPECT_NE(places::rename(folder.dir, "Shore.jpg", "x/y"), "");
  EXPECT_NE(places::rename(folder.dir, "Shore.jpg", "x.y"), "");
  EXPECT_NE(places::rename(folder.dir, "Gone.jpg", "Here"), "");
  EXPECT_TRUE(fs::exists(folder.dir / "Shore.jpg"));

  // Only the size of its letters, and to its own name.
  EXPECT_EQ(places::rename(folder.dir, "Shore.jpg", "SHORE"), "");
  EXPECT_EQ(ids(places::list(folder.dir)), (std::vector<std::string> {"Beachfront.jpg", "SHORE.jpg"}));
  EXPECT_EQ(places::rename(folder.dir, "SHORE.jpg", "SHORE"), "");

  // A file in the way stops it, and nothing has moved.
  folder.put("Free.card.jpg", "left behind by something");
  EXPECT_NE(places::rename(folder.dir, "SHORE.jpg", "Free"), "");
  EXPECT_TRUE(fs::exists(folder.dir / "SHORE.jpg"));
  EXPECT_TRUE(fs::exists(folder.dir / "SHORE.scan.bin"));
  EXPECT_FALSE(fs::exists(folder.dir / "Free.jpg"));
}

TEST(Places, RemovingMovesAndDeletesNothing) {
  folder_t folder;
  folder.put("Shore.jpg", "the first one");
  folder.put("Shore.card.jpg");
  folder.put("Shore.scan.bin");
  folder.put("Other.jpg");

  EXPECT_EQ(places::remove(folder.dir, "Shore.jpg"), "");
  EXPECT_EQ(ids(places::list(folder.dir)), (std::vector<std::string> {"Other.jpg"}));
  EXPECT_TRUE(fs::exists(folder.dir / "Removed" / "Shore.jpg"));
  EXPECT_TRUE(fs::exists(folder.dir / "Removed" / "Shore.card.jpg"));
  EXPECT_TRUE(fs::exists(folder.dir / "Removed" / "Shore.scan.bin"));
  EXPECT_EQ(places::removed_count(folder.dir), 1);
  EXPECT_NE(places::remove(folder.dir, "Shore.jpg"), "");

  // A second place of that name keeps the first one's files.
  folder.put("Shore.jpg", "a second of that name");
  EXPECT_EQ(places::remove(folder.dir, "Shore.jpg"), "");
  EXPECT_TRUE(fs::exists(folder.dir / "Removed" / "Shore (2).jpg"));
  EXPECT_EQ(fs::file_size(folder.dir / "Removed" / "Shore.jpg"), 13u);
  EXPECT_EQ(places::removed_count(folder.dir), 2);

  // What is in "Removed" is not offered, and cannot be asked for.
  EXPECT_EQ(places::file(folder.dir, "Removed/Shore.jpg", "picture"), std::nullopt);
  EXPECT_EQ(places::file(folder.dir, "Shore.jpg", "picture"), std::nullopt);
}

TEST(Places, TheCatalogIsKeptAsHandedOverAndAskedForOnce) {
  // Nothing yet, and nothing asked of the companion app until the console looks.
  EXPECT_FALSE(places::set_catalog("not json"));
  EXPECT_FALSE(places::set_catalog(R"({"items":7})"));
  EXPECT_FALSE(places::set_catalog(R"([1,2])"));
  EXPECT_TRUE(places::catalog().empty());
  EXPECT_EQ(places::catalog_wanted(), 0);
  places::want_catalog(false);
  EXPECT_EQ(places::catalog_wanted(), 1);
  // A fresh one asked for is not forgotten by a plain ask after it.
  places::want_catalog(true);
  places::want_catalog(false);
  EXPECT_EQ(places::catalog_wanted(), 2);
  const std::string handed = R"({"items":[{"id":"2006661698","title":"Russell's Lab"}],"here":["2006661698"],"fetched":1800000000})";
  EXPECT_TRUE(places::set_catalog(handed));
  EXPECT_EQ(places::catalog(), handed);
  EXPECT_EQ(places::catalog_wanted(), 0);
  // Something that is not a catalog leaves the one that is there.
  EXPECT_FALSE(places::set_catalog("{}"));
  EXPECT_EQ(places::catalog(), handed);
}
