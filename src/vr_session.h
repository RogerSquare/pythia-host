/**
 * @file src/vr_session.h
 * @brief What the host knows and keeps about VR (fork): the owner's settings, how each game's
 *        hands are held, and where the session the companion app runs has got to.
 *
 * The host does not run VR itself. SteamVR, the game and the endpoint a headset connects to all
 * have to run as the signed-in user, which the companion (tray) app does. The host is the part
 * that paired devices and the web UI can reach, so it stands between them: a headset asks here
 * for a game in VR, the companion app collects the request and reports back where the session
 * is, and the headset reads that here.
 *
 * The hand settings are kept here as well, and written to a small text file the SteamVR driver
 * reads while a game runs, so that they outlive SteamVR's own settings being put back after a
 * session.
 *
 * One thing only the host can do, because it takes an administrator: games that use OpenXR go
 * to the PC's one system-wide OpenXR runtime, which is often another VR program's. When the owner
 * has said so, the host makes SteamVR that runtime while a session runs and puts back what it
 * was when the session is over.
 */
#pragma once

// standard includes
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// lib includes
#include <nlohmann/json.hpp>

namespace vr_session {

  /// Steam's number for SteamVR itself. Asked for in a game's place, it means SteamVR by itself:
  /// no game is started into it, and the wearer is in SteamVR's own Home.
  constexpr int steamvr_app_id = 250820;

  /// How long a pause of the hands' inputs lasts when it is not asked for again (seconds).
  constexpr std::int64_t pause_seconds = 8;
  /// The companion app reports every second; after this long without a report it counts as gone.
  constexpr std::int64_t companion_alive_seconds = 6;
  /// A companion app silent for this long is taken to be gone for good, session and all: what
  /// only it could have asked to be put back is then put back without it.
  constexpr std::int64_t companion_gone_seconds = 20;
  /// How long a start that was asked for counts as under way before the companion app says so itself.
  constexpr std::int64_t asked_seconds = 6;
  /// The two ways a VR picture can reach a headset. A headset that says nothing speaks the first.
  constexpr std::string_view route_cloudxr = "cloudxr";  ///< NVIDIA CloudXR: needs an RTX card.
  constexpr std::string_view route_open = "open";  ///< ALVR's driver and protocol: any graphics card with a video encoder.
  /// The name the hold for every game without its own is kept under.
  constexpr std::string_view default_hold = "default";

  /**
   * @brief How one hand holds things: a turn and a shift about the grip of a controller.
   *
   * Turns in degrees, shifts in metres. All zero is how SteamVR itself poses a hand on a Touch.
   */
  struct hold_t {
    double pitch = 0;
    double yaw = 0;
    double roll = 0;
    double x = 0;
    double y = 0;
    double z = 0;

    bool operator==(const hold_t &) const = default;
  };

  /**
   * @brief Both hands. A left hand without numbers of its own is the mirror of the right.
   */
  struct hands_t {
    hold_t right;
    std::optional<hold_t> left;

    bool operator==(const hands_t &) const = default;
  };

  /**
   * @brief How a headset wants its VR session: the way the picture travels, and what it shows.
   *
   * The numbers are for the open route, whose driver has to be told them before SteamVR starts.
   * 0: not said, and the companion app takes what most headsets can do.
   */
  struct wanted_t {
    std::string route {route_cloudxr};
    int width = 0;  ///< Pixels for one eye.
    int height = 0;
    int fps = 0;
  };

  bool is_route(std::string_view word);
  /// What a headset asked for, from the names `route`, `width`, `height` and `fps`. Nothing when
  /// the route is none of ours; a number out of reason counts as not said.
  std::optional<wanted_t> wanted_from(const std::map<std::string, std::string> &values);

  /// Keeps a turn or a shift within what makes sense; `name` is "pitch", "yaw", "roll", "x", "y" or "z".
  double within_limits(std::string_view name, double value);
  /// The hand the game draws: "grip" (holding the controller), "fingers" (the wearer's own) or "hidden".
  bool is_glove(std::string_view word);
  /// The gesture that stands in for the grip button: "middle" (middle-finger pinch), "fist" or "none".
  bool is_grip(std::string_view word);
  /// What the wearer plays with: "auto" (controllers when the headset has them, else hands), "hands" or "controllers".
  bool is_input(std::string_view word);
  /// What games are told the headset's controllers are: "sense" (PlayStation VR2 Sense) or "touch" (Oculus Touch).
  bool is_controller_like(std::string_view word);
  /// Whether games are given a controller to draw: "shown", or "hidden" (nothing, for a game that draws it over its own gun).
  bool is_controller_model(std::string_view word);
  /**
   * @brief Whether `value` is one the choice `name` can have.
   *
   * The choices are glove, grip, input, controller_like and controller_model. There is one set for
   * every game, and any game can have its own of any of them.
   */
  bool is_choice(std::string_view name, std::string_view value);
  /// Said by a headset in a choice's place, or the hold's: the game's own goes, and it is as every game again.
  constexpr std::string_view as_every_game = "default";
  /// More tracked controllers than this are not believed of a headset.
  constexpr int most_controllers = 4;

  /**
   * @brief Everything kept about VR, with no file or clock of its own, so that it can be tested.
   */
  class store_t {
  public:
    // ---- what is saved ------------------------------------------------------------------------
    std::string kit;  ///< The folder the VR parts are in. Empty: not set.
    std::string address;  ///< The address headsets connect to. Empty: the companion app chooses.
    std::string glove = "grip";
    std::string grip = "middle";
    /// Hands or the headset's tracked controllers. A headset presents a bare hand to the PC as a
    /// controller as well, so which of the two a game gets has to be said; it is not seen.
    std::string input = "auto";
    std::string controller_like = "sense";
    /// What a game is given to draw for a controller, and for a bare hand standing in for one.
    std::string controller_model = "shown";
    std::map<std::string, hands_t> holds;  ///< By Steam app id, or default_hold.
    /// What single games have of their own of the five choices above, by Steam app id and then by the
    /// choice's name. What a game does not have here is as for every game. Kept by game because two of
    /// them are read by the driver when SteamVR starts: the headset can set a game's before it is started.
    std::map<std::string, std::map<std::string, std::string>> own_choices;
    /// The owner allows SteamVR to be made the PC's OpenXR runtime for the length of a session.
    bool openxr_switch = false;
    /// What the PC's OpenXR runtime was before a session changed it; empty when nothing is to be put back.
    std::string openxr_before;
    /// What it was changed to: only that is ever put back from.
    std::string openxr_set;

    nlohmann::json saved() const;
    /// Takes what it can read and leaves the rest as it is: a file edited by hand must not stop the host.
    void load(const nlohmann::json &tree);

    // ---- the session, as the companion app reports it -------------------------------------------
    nlohmann::json state = nlohmann::json::object();
    nlohmann::json pc = nlohmann::json::object();
    std::int64_t synced_at = 0;
    std::int64_t pause_until = 0;
    /// How many tracked controllers the headset last said it has switched on. For the session it
    /// was said in: nobody says "none" for a headset that has gone.
    int controllers_seen = 0;
    std::vector<nlohmann::json> requests;
    /// The last start asked for, and when: until the companion app reports on it, a device that
    /// asks where the session is must not be told about the one before (still idle, or failed).
    int asked_app = 0;
    std::int64_t asked_at = 0;

    bool companion_alive(std::int64_t now) const;
    /// The Steam app id of the game a session is running for, or 0.
    int session_app(std::int64_t now) const;
    /// A session is under way, as far as the companion app has said.
    bool session_active(std::int64_t now) const;
    /// SteamVR's own OpenXR runtime file, as the companion app found it. Empty: not said.
    std::string steamvr_openxr() const;

    /**
     * @brief What to do about the PC's OpenXR runtime now, given what it is.
     * @param current The runtime file the PC has now.
     * @param steamvr SteamVR's runtime file, already checked to be SteamVR's; empty when it is not.
     * @return The file to make it, or empty to leave it. Remembers what to put back.
     */
    std::string openxr_wanted(const std::string &current, const std::string &steamvr, std::int64_t now);

    /**
     * @brief The same question when the companion app has gone silent in the middle of a session
     *        (it crashed, or its user signed out): nobody will come to say the session is over.
     * @return The file to put back once it has been silent for companion_gone_seconds, else empty.
     */
    std::string openxr_abandoned(const std::string &current, std::int64_t now);
    /// A choice as a game gets it: its own, else the one for every game (which is also what 0 gets).
    std::string choice(std::string_view name, int app_id) const;
    /// Whether a game gets the controllers (and not the hands): as chosen, or on "auto" when the
    /// headset has said it has some.
    bool controllers_in_use(int app_id) const;
    /// The name of the hold a session for `app_id` uses: its own if it has one, else the default.
    std::string hold_key(int app_id) const;
    hands_t hold_for(int app_id) const;

    /**
     * @brief The companion app's report: remember it, and hand over what has been asked since.
     * @return `{"status":true,"requests":[...],"settings":{"kit":..,"address":..}}`
     */
    nlohmann::json sync(const nlohmann::json &body, std::int64_t now);

    /// Why a session cannot be started now, in words for a person; empty when it can.
    std::string cannot_start(std::int64_t now, std::string_view route = route_cloudxr) const;
    void ask_start(int app_id, const std::string &device, std::int64_t now, const std::string &address = {}, const wanted_t &wanted = {});
    void ask_stop();

    /// What a headset is told: `{"companion":true,"ready":true,"stage":"waiting","ip":..,...}`.
    /// `ready` is about the CloudXR route, as it always was; `routes` lists every route that is ready.
    nlohmann::json device_status(std::int64_t now) const;

    /**
     * @brief Hand values by name, as a headset sends them.
     *
     * Names: pitch, yaw, roll, x, y, z for the right hand and the same with "left." in front
     * for the left; glove; grip; input; controller_like; controller_model; pause (1 or 0); controllers (how many
     * tracked controllers the headset has switched on). Unknown names and values that are not numbers are skipped.
     * Numbers and choices are for one game: the one `appid` names (0: for every game), else the one
     * the session is running, else every game. A game gets its own hold the first time a number of
     * it is set, and its own of a choice when that is chosen. "default" as a choice, or as `hold`,
     * takes the game's own away again.
     *
     * @return Whether anything that is saved has changed.
     */
    bool change_hands(const std::map<std::string, std::string> &values, std::int64_t now);
    /// The game `values` is about, as said above; nothing when `appid` is there and is no number of a game.
    std::optional<int> game_meant(const std::map<std::string, std::string> &values, std::int64_t now) const;
    /// The same names and values, a line each, for the headset: what `change_hands` reads, as the
    /// game `app_id` gets them, and which of them are its own.
    std::string hands_text(std::int64_t now, int app_id) const;
    std::string hands_text(std::int64_t now) const {
      return hands_text(now, session_app(now));
    }
    /// The file the SteamVR driver reads: the hold in use now, the choices, the pause, and whether
    /// games get the hands or the controllers.
    std::string hands_file(std::int64_t now) const;

    /// From the web UI. Returns what was wrong, or empty.
    std::string set_settings(const nlohmann::json &body);
    std::string set_hold(const nlohmann::json &body);

    /// For the web UI: settings, every hold, the session and what the PC has.
    nlohmann::json overview(std::int64_t now) const;
  };

  // ---- the host's own store, with its files ------------------------------------------------------

  /**
   * @brief Read what was saved and write the driver's file.
   * @param settings_file Where the settings and holds are saved (in the host's config folder).
   * @param hands_file The file the SteamVR driver reads; empty for none.
   */
  void init(const std::filesystem::path &settings_file, const std::filesystem::path &hands_file);

  nlohmann::json sync(const nlohmann::json &body);
  nlohmann::json device_status();
  /// Asks for a game in VR. Returns why not, or empty when the request waits for the companion app.
  /// `address` is where the device asked from: the companion app measures the delay to it, and on
  /// the open route it is the only address the driver will send a picture to.
  std::string device_start(int app_id, const std::string &device, const std::string &address = {}, const wanted_t &wanted = {});
  void device_stop();
  /// Changes what `values` names (when `may_change`) and returns the hand values as text.
  std::string device_hands(const std::map<std::string, std::string> &values, bool may_change);
  nlohmann::json overview();
  std::string set_settings(const nlohmann::json &body);
  std::string set_hold(const nlohmann::json &body);

}  // namespace vr_session
