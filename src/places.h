/**
 * @file src/places.h
 * @brief The pictures this PC offers a paired device as places to sit in (fork).
 *
 * The headset app draws a 360-degree picture all round its wearer. Such pictures are made on
 * the PC (captured from a game, say), and this is how they get to the headset: the PC's owner
 * puts them in one folder, and a paired device may list that folder and fetch from it.
 *
 * A place is one picture file directly in the folder: `Crypt room.jpg`. Beside it may sit its
 * parts, each named after it:
 *
 *   `Crypt room.card.jpg`      a small picture for lists                        ("card")
 *   `Crypt room.depth.png`     how far away everything in the picture is        ("depth")
 *   `Crypt room.motion.mp4`    a looping film of what moves in the place        ("motion")
 *   `Crypt room.motion.json`   where each part of that film belongs             ("motion-map")
 *   `Crypt room.<part>.<end>`  any other part: its name is `<part>` (lower-case letters,
 *                              digits, hyphens), its ending one of jpg, jpeg, png, heic, heif,
 *                              mp4, json, bin. The headset app's solid model of a place comes
 *                              this way, as "scan" and "scan-picture".
 *
 * Nothing else in the folder is offered, and nothing outside it can be asked for: a device
 * names a place by the name the list gave it and a part by its name, and both are looked up
 * among the files that are there, never joined to a path.
 */
#pragma once

// standard includes
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// lib includes
#include <nlohmann/json.hpp>

namespace places {
  /// A file larger than this is not offered: an answer is read into memory before it is sent.
  constexpr std::uintmax_t MAX_BYTES = 512ull * 1024 * 1024;

  /**
   * @brief The folder places are offered from: the `places_dir` setting, or without one
   * "Pythia Places" in the PC's shared pictures folder, which every user of the PC can write to.
   */
  std::filesystem::path folder();

  /// Makes the folder if it is not there, so that its owner finds it. Failing is not an error.
  void make_folder(const std::filesystem::path &dir);

  /**
   * @brief What a folder offers.
   * @return `{"folder":"...","places":[{"id":"Crypt room.jpg","name":"Crypt room",
   * "bytes":15546699,"modified":1766690000,"card":true,
   * "parts":{"card":{"bytes":23959,"modified":1766690000},"depth":{...}}}]}`, by name.
   * `modified` is in seconds since 1970. A folder that is not there offers nothing.
   */
  nlohmann::json list(const std::filesystem::path &dir);

  /**
   * @brief The file behind one of a folder's places.
   * @param id The place's `id` from the list.
   * @param part "picture", or the name of one of its parts as the list gave it.
   * @return Nothing if the folder has no such place, or the place no such part.
   */
  std::optional<std::filesystem::path> file(const std::filesystem::path &dir, const std::string &id, const std::string &part);

  /// "image/jpeg" and the like for a file that can be a place's picture or one of its parts;
  /// empty for any other.
  std::string content_type(const std::filesystem::path &file);

  /// Whether a file can be a place's picture, going by its ending.
  bool is_picture(const std::filesystem::path &file);

  // ---- Changing the folder: for the PC's owner, from the web console. Never for a device. ----

  /**
   * @brief Whether text can be a place's name: 1 to 80 bytes, no dot (a dot would make it read
   * as another place's part), none of `\ / : * ? " < > |`, no control character, and no
   * space at either end. It becomes a file's name as it is.
   */
  bool is_name(const std::string &name);

  /**
   * @brief Adds a place, or a small picture for one.
   * @param name The place's name. For part "card", the name of a place that is there.
   * @param ending "jpg", "jpeg", "png", "heic" or "heif" for part "picture"; a card is a jpg.
   * @param part "picture" (a new place) or "card".
   * @return Empty when it is done; otherwise why not, in words for a person. Nothing that is
   * there is ever written over by a new place.
   */
  std::string add(const std::filesystem::path &dir, const std::string &name, const std::string &ending, const std::string &part, std::string_view bytes);

  /// Gives a place, and every part of it, a new name. Empty when done; otherwise why not.
  std::string rename(const std::filesystem::path &dir, const std::string &id, const std::string &name);

  /**
   * @brief Takes a place out of what is offered: its picture and parts are moved into the
   * folder "Removed" inside the places folder, which is not offered. Nothing is deleted;
   * moving the files back brings the place back.
   * @return Empty when done; otherwise why not.
   */
  std::string remove(const std::filesystem::path &dir, const std::string &id);

  /// How many places stand in "Removed".
  int removed_count(const std::filesystem::path &dir);

  // ---- the SteamVR Home catalog ------------------------------------------------------------
  //
  // Steam's Workshop has thousands of environments made for SteamVR Home, each a place in
  // waiting. Steam lists them only to someone with a key of their own, and the key stays with
  // the companion app (the tray), which runs as the PC's owner: it fetches the list and hands
  // it over here as it is, and the web console browses it. Kept in memory only; the companion
  // app hands it over again when asked.

  /**
   * @brief Takes the catalog from the companion app.
   * @param json An object with an "items" array, as text.
   * @return False, and nothing kept, when it is not that.
   */
  bool set_catalog(const std::string &json);
  /// The catalog as it was handed over, or nothing before it has been.
  std::string catalog();
  /// The console asks for the catalog (there is none yet), or for a fresh one from Steam.
  void want_catalog(bool fresh);
  /// What the companion app is to do: 0 nothing, 1 hand over what it has, 2 ask Steam again first.
  int catalog_wanted();
}  // namespace places
