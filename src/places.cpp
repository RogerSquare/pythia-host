/**
 * @file src/places.cpp
 * @brief The pictures this PC offers a paired device as places to sit in (fork). See places.h.
 */
// class header include
#include "places.h"

// standard includes
#include <algorithm>
#include <mutex>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <system_error>
#include <vector>

// local includes
#include "branding.h"
#include "config.h"
#include "platform/common.h"

namespace fs = std::filesystem;

namespace places {
  namespace {
    /// What marks a place's small picture: `Crypt room.card.jpg` beside `Crypt room.jpg`.
    const std::string CARD_ENDING = ".card.jpg";

    /// A place's parts: the name a device asks by, and what the file's name ends in after the
    /// place's own name.
    struct part_name_t {
      const char *name;
      const char *ending;
    };
    constexpr part_name_t PARTS[] = {
      {"card", ".card.jpg"},
      {"depth", ".depth.png"},
      {"motion", ".motion.mp4"},
      {"motion-map", ".motion.json"},
    };

    /// Whether text can be a part's name: lower-case letters, digits and hyphens, not long.
    bool is_part_name(const std::string &text) {
      return !text.empty() && text.size() <= 24 && std::all_of(text.begin(), text.end(), [](unsigned char letter) {
        return (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '-';
      });
    }

    bool is_known_part(const std::string &name) {
      return std::any_of(std::begin(PARTS), std::end(PARTS), [&](const part_name_t &part) {
        return name == part.name;
      });
    }

    std::string utf8(const fs::path &path) {
      const auto text = path.u8string();
      return {text.begin(), text.end()};
    }

    fs::path from_utf8(const std::string &text) {
      return fs::path {std::u8string {text.begin(), text.end()}};
    }

    /// Lower case for the letters a to z only, which is all a file's ending is compared by.
    std::string lower(std::string text) {
      std::transform(text.begin(), text.end(), text.begin(), [](unsigned char letter) {
        return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : static_cast<char>(letter);
      });
      return text;
    }

    fs::path part_of(const fs::path &picture, const std::string &ending) {
      auto part = picture;
      part.replace_extension(ending);
      return part;
    }

    fs::path card_of(const fs::path &picture) {
      return part_of(picture, CARD_ENDING);
    }

    /// The files that are parts of a place, by the part's name. The four with names of their
    /// own (PARTS), and any other file beside the place called `<place>.<part>.<ending>` whose
    /// ending is one a part may have: the headset app can then be given new kinds of part
    /// without this program being changed.
    std::map<std::string, fs::path> part_files(const fs::path &picture) {
      std::map<std::string, fs::path> found;
      const auto usable = [](const fs::path &file) {
        std::error_code ec;
        if (!fs::is_regular_file(file, ec) || ec) {
          return false;
        }
        const auto bytes = fs::file_size(file, ec);
        return !ec && bytes > 0 && bytes <= MAX_BYTES;
      };
      for (const auto &part : PARTS) {
        const auto file = part_of(picture, part.ending);
        if (usable(file)) {
          found[part.name] = file;
        }
      }
      try {
        const auto lead = utf8(picture.stem()) + ".";
        std::error_code ec;
        for (fs::directory_iterator it {picture.parent_path(), ec}, end; !ec && it != end; it.increment(ec)) {
          const auto &file = it->path();
          if (file == picture || content_type(file).empty()) {
            continue;
          }
          const auto stem = utf8(file.stem());       // "Crypt room.scan" of "Crypt room.scan.bin"
          if (!stem.starts_with(lead)) {
            continue;
          }
          const auto name = stem.substr(lead.size());
          if (!is_part_name(name) || is_known_part(name) || found.contains(name) || !usable(file)) {
            continue;
          }
          // The four named parts' own files are not offered a second time under another name.
          const auto whole = lower(utf8(file.filename()));
          if (std::any_of(std::begin(PARTS), std::end(PARTS), [&](const part_name_t &part) {
                return whole.ends_with(part.ending);
              })) {
            continue;
          }
          found[name] = file;
        }
      } catch (const std::exception &) {
        // A name that will not go into UTF-8: not a part.
      }
      return found;
    }

    /// The parts a place has, each with its size and when it was written.
    nlohmann::json parts_of(const fs::path &picture) {
      auto found = nlohmann::json::object();
      for (const auto &[name, file] : part_files(picture)) {
        std::error_code ec;
        const auto bytes = fs::file_size(file, ec);
        const auto written = fs::last_write_time(file, ec);
        const auto modified = ec ? 0 : std::chrono::duration_cast<std::chrono::seconds>(std::chrono::file_clock::to_sys(written).time_since_epoch()).count();
        found[name] = {{"bytes", bytes}, {"modified", static_cast<std::int64_t>(modified)}};
      }
      return found;
    }

    struct place_t {
      fs::path picture;
      std::string id;
      std::string name;
      std::uintmax_t bytes;
      std::int64_t modified;
      bool card;
    };

    /// The folder's places, by name. Anything that cannot be read is left out, not reported.
    std::vector<place_t> read(const fs::path &dir) {
      std::vector<place_t> found;
      std::error_code ec;
      for (fs::directory_iterator it {dir, ec}, end; !ec && it != end; it.increment(ec)) {
        try {
          std::error_code each;
          if (!it->is_regular_file(each) || each) {
            continue;
          }
          const auto &picture = it->path();
          const auto id = utf8(picture.filename());
          if (id.empty() || id.front() == '.' || lower(id).ends_with(CARD_ENDING) || !is_picture(picture)) {
            continue;
          }
          const auto bytes = it->file_size(each);
          if (each || bytes == 0 || bytes > MAX_BYTES) {
            continue;
          }
          const auto written = it->last_write_time(each);
          const auto modified = each ? 0 : std::chrono::duration_cast<std::chrono::seconds>(std::chrono::file_clock::to_sys(written).time_since_epoch()).count();
          found.push_back({picture, id, utf8(picture.stem()), bytes, static_cast<std::int64_t>(modified), fs::is_regular_file(card_of(picture), each)});
        } catch (const std::exception &) {
          // A name that will not go into UTF-8: not offered.
        }
      }
      // A picture named after another picture in the folder, with a part's name added
      // ("Crypt room.depth.png" beside "Crypt room.jpg"), is that place's part, not a place.
      std::set<std::string> stems;
      for (const auto &place : found) {
        stems.insert(place.name);
      }
      std::erase_if(found, [&](const place_t &place) {
        const auto dot = place.name.rfind('.');
        return dot != std::string::npos && dot > 0 && is_part_name(place.name.substr(dot + 1)) && stems.contains(place.name.substr(0, dot));
      });
      std::sort(found.begin(), found.end(), [](const place_t &a, const place_t &b) {
        const auto left = lower(a.name);
        const auto right = lower(b.name);
        return left != right ? left < right : a.id < b.id;
      });
      return found;
    }
  }  // namespace

  fs::path folder() {
    if (!config::sunshine.places_dir.empty()) {
      return from_utf8(config::sunshine.places_dir);
    }
#ifdef _WIN32
    const wchar_t *shared = _wgetenv(L"PUBLIC");
    return fs::path {shared ? shared : L"C:\\Users\\Public"} / L"Pictures" / (BRAND_VENDOR_W L" Places");
#else
    return platf::appdata() / "places";
#endif
  }

  void make_folder(const fs::path &dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
  }

  nlohmann::json list(const fs::path &dir) {
    auto entries = nlohmann::json::array();
    for (const auto &place : read(dir)) {
      entries.push_back({
        {"id", place.id},
        {"name", place.name},
        {"bytes", place.bytes},
        {"modified", place.modified},
        {"card", place.card},
        {"parts", parts_of(place.picture)},
      });
    }
    std::string where;
    try {
      where = utf8(dir);
    } catch (const std::exception &) {
    }
    return {{"folder", where}, {"places", entries}};
  }

  std::optional<fs::path> file(const fs::path &dir, const std::string &id, const std::string &part) {
    if (id.empty()) {
      return std::nullopt;
    }
    // The part is looked up among the files found beside the place: nothing of the device's
    // wording goes into a file's name.
    if (part != "picture" && !is_part_name(part)) {
      return std::nullopt;
    }
    for (const auto &place : read(dir)) {
      if (place.id != id) {
        continue;
      }
      if (part == "picture") {
        return place.picture;
      }
      const auto files = part_files(place.picture);
      const auto found = files.find(part);
      return found == files.end() ? std::nullopt : std::optional {found->second};
    }
    return std::nullopt;
  }

  bool is_picture(const fs::path &file) {
    return content_type(file).starts_with("image/");
  }

  bool is_name(const std::string &name) {
    if (name.empty() || name.size() > 80 || name.front() == ' ' || name.back() == ' ') {
      return false;
    }
    return std::none_of(name.begin(), name.end(), [](unsigned char letter) {
      return letter < 0x20 || letter == 0x7f || std::string_view {"\\/:*?\"<>|."}.find(static_cast<char>(letter)) != std::string_view::npos;
    });
  }

  namespace {
    const char *const REMOVED = "Removed";

    /// The place of that id, among what the folder offers.
    std::optional<place_t> find(const fs::path &dir, const std::string &id) {
      for (auto &place : read(dir)) {
        if (place.id == id) {
          return place;
        }
      }
      return std::nullopt;
    }

    /// Whether the folder has a place of that name already, large and small letters alike.
    bool taken(const fs::path &dir, const std::string &name, const std::string &but_not = {}) {
      const auto wanted = lower(name);
      const auto places = read(dir);
      return std::any_of(places.begin(), places.end(), [&](const place_t &place) {
        return place.id != but_not && lower(place.name) == wanted;
      });
    }

    /// A place's files: its picture, and each of its parts.
    std::vector<fs::path> files_of(const place_t &place) {
      std::vector<fs::path> files {place.picture};
      for (const auto &[name, file] : part_files(place.picture)) {
        files.push_back(file);
      }
      return files;
    }

    /// Moves files, each to its new place; if one will not go, the ones that went come back.
    bool move_all(const std::vector<std::pair<fs::path, fs::path>> &moves) {
      std::error_code ec;
      for (std::size_t done = 0; done < moves.size(); done++) {
        fs::rename(moves[done].first, moves[done].second, ec);
        if (ec) {
          for (std::size_t back = done; back-- > 0;) {
            std::error_code ignored;
            fs::rename(moves[back].second, moves[back].first, ignored);
          }
          return false;
        }
      }
      return true;
    }
  }  // namespace

  std::string add(const fs::path &dir, const std::string &name, const std::string &ending, const std::string &part, std::string_view bytes) {
    if (!is_name(name)) {
      return "That name cannot be used. Leave out dots and the characters \\ / : * ? \" < > |.";
    }
    if (bytes.empty()) {
      return "The picture is empty.";
    }
    if (bytes.size() > MAX_BYTES) {
      return "The picture is too large (512 MB at most).";
    }
    make_folder(dir);
    fs::path target;
    try {
      if (part == "card") {
        const auto wanted = lower(name);
        const auto places = read(dir);
        const auto place = std::find_if(places.begin(), places.end(), [&](const place_t &each) {
          return lower(each.name) == wanted;
        });
        if (place == places.end()) {
          return "There is no place of that name to give a small picture to.";
        }
        target = card_of(place->picture);
      } else if (part == "picture") {
        const auto end = lower(ending);
        if (end != "jpg" && end != "jpeg" && end != "png" && end != "heic" && end != "heif") {
          return "A place is a JPEG, PNG or HEIC picture.";
        }
        if (taken(dir, name)) {
          return "There is a place of that name already.";
        }
        target = dir / from_utf8(name + "." + end);
        std::error_code ec;
        if (fs::exists(target, ec)) {
          return "There is a file of that name already.";
        }
      } else {
        return "Only a place's picture or its small picture can be added.";
      }
      // Written beside it under another name first, so that a device never fetches half a picture.
      auto partial = target;
      partial += ".part";
      {
        std::ofstream out {partial, std::ios::binary | std::ios::trunc};
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!out) {
          std::error_code ignored;
          fs::remove(partial, ignored);
          return "The picture could not be written into the places folder.";
        }
      }
      std::error_code ec;
      fs::rename(partial, target, ec);
      if (ec) {
        std::error_code ignored;
        fs::remove(partial, ignored);
        return "The picture could not be put into the places folder.";
      }
    } catch (const std::exception &) {
      return "The picture could not be written into the places folder.";
    }
    return {};
  }

  std::string rename(const fs::path &dir, const std::string &id, const std::string &name) {
    if (!is_name(name)) {
      return "That name cannot be used. Leave out dots and the characters \\ / : * ? \" < > |.";
    }
    try {
      const auto place = find(dir, id);
      if (!place) {
        return "That place is not there any more.";
      }
      if (place->name == name) {
        return {};
      }
      if (taken(dir, name, id)) {
        return "There is a place of that name already.";
      }
      // "Crypt room.scan.bin" becomes "<name>.scan.bin": what follows the old name is kept.
      const auto old_stem = utf8(place->picture.stem());
      std::vector<std::pair<fs::path, fs::path>> moves;
      for (const auto &file : files_of(*place)) {
        const auto whole = utf8(file.filename());
        const auto to = dir / from_utf8(name + whole.substr(old_stem.size()));
        std::error_code ec;
        // (The same file under another spelling of its name is not in the way of itself.)
        if (fs::exists(to, ec) && !fs::equivalent(to, file, ec)) {
          return "A file named " + utf8(to.filename()) + " is in the way.";
        }
        moves.emplace_back(file, to);
      }
      return move_all(moves) ? std::string {} : "The place's files could not be renamed. Is one of them open?";
    } catch (const std::exception &) {
      return "The place's files could not be renamed.";
    }
  }

  std::string remove(const fs::path &dir, const std::string &id) {
    try {
      const auto place = find(dir, id);
      if (!place) {
        return "That place is not there any more.";
      }
      const auto removed = dir / REMOVED;
      std::error_code ec;
      fs::create_directories(removed, ec);
      if (ec) {
        return "The folder for removed places could not be made.";
      }
      // A place of that name removed before keeps its files: this one goes in under "name (2)".
      const auto old_stem = utf8(place->picture.stem());
      const auto files = files_of(*place);
      for (int number = 1; number < 100; number++) {
        const auto stem = number == 1 ? old_stem : old_stem + " (" + std::to_string(number) + ")";
        std::vector<std::pair<fs::path, fs::path>> moves;
        bool free = true;
        for (const auto &file : files) {
          const auto to = removed / from_utf8(stem + utf8(file.filename()).substr(old_stem.size()));
          if (fs::exists(to, ec)) {
            free = false;
            break;
          }
          moves.emplace_back(file, to);
        }
        if (free) {
          return move_all(moves) ? std::string {} : "The place's files could not be moved. Is one of them open?";
        }
      }
      return "The folder for removed places is full of places of that name.";
    } catch (const std::exception &) {
      return "The place's files could not be moved.";
    }
  }

  int removed_count(const fs::path &dir) {
    return static_cast<int>(read(dir / REMOVED).size());
  }

  std::string content_type(const fs::path &file) {
    std::string ending;
    try {
      ending = lower(utf8(file.extension()));
    } catch (const std::exception &) {
      return {};
    }
    if (ending == ".jpg" || ending == ".jpeg") {
      return "image/jpeg";
    }
    if (ending == ".png") {
      return "image/png";
    }
    if (ending == ".heic" || ending == ".heif") {
      return "image/heic";
    }
    if (ending == ".mp4") {
      return "video/mp4";
    }
    if (ending == ".json") {
      return "application/json";
    }
    if (ending == ".bin") {
      return "application/octet-stream";
    }
    return {};
  }

  namespace {
    std::mutex catalog_mutex;
    std::string catalog_text;
    int catalog_asked = 0;
  }  // namespace

  bool set_catalog(const std::string &json) {
    try {
      const auto tree = nlohmann::json::parse(json);
      if (!tree.is_object() || !tree.contains("items") || !tree["items"].is_array()) {
        return false;
      }
    } catch (const nlohmann::json::exception &) {
      return false;
    }
    std::lock_guard lock {catalog_mutex};
    catalog_text = json;
    catalog_asked = 0;
    return true;
  }

  std::string catalog() {
    std::lock_guard lock {catalog_mutex};
    return catalog_text;
  }

  void want_catalog(bool fresh) {
    std::lock_guard lock {catalog_mutex};
    catalog_asked = std::max(catalog_asked, fresh ? 2 : 1);
  }

  int catalog_wanted() {
    std::lock_guard lock {catalog_mutex};
    return catalog_asked;
  }
}  // namespace places
