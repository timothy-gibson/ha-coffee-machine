#include "coffee_machine.h"
#include <algorithm>
#include <cstring>

namespace esphome::coffee_machine {

using tessera::CardColor;
using tessera::Font;
using tessera::Tone;
namespace ui = tessera::ui;

static constexpr uint32_t ASK_FOR_MS = 4000;   // how long "Tap again" stands, as on Tessera's own tiles
static const char *const ICON_WAKE = "\U000F0020";    // mdi:alarm
static const char *const ICON_POWER = "\U000F0425";   // mdi:power

enum class State : uint8_t { NONE, OFF, WAKING, HEATING, READY, SLEEPING, AWAY };
enum class Act : uint8_t { NONE, WAKE, POWER };
enum class Place : uint8_t { TILE, CARD };

// ---- Small tools ----

static int lh(Font f) { return ui::line_height(f); }
static void box(lv_obj_t *o, int x, int y, int w, int h) {
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, std::max(1, w), std::max(1, h));
}
static void show(lv_obj_t *o, bool on) {
  if (!o || on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}
static void ink(lv_obj_t *l, lv_color_t c) {
  if (l && !lv_color_eq(lv_obj_get_style_text_color(l, LV_PART_MAIN), c)) lv_obj_set_style_text_color(l, c, 0);
}
static void fill(lv_obj_t *o, lv_color_t c) {
  if (o && !lv_color_eq(lv_obj_get_style_bg_color(o, LV_PART_MAIN), c)) lv_obj_set_style_bg_color(o, c, 0);
}
// "4:07", or "1:04:07" from an hour on: the time as the dashboard card counts it.
static std::string count(uint32_t s) {
  char out[16];
  if (s >= 3600) snprintf(out, sizeof(out), "%u:%02u:%02u", unsigned(s / 3600), unsigned(s / 60 % 60), unsigned(s % 60));
  else snprintf(out, sizeof(out), "%u:%02u", unsigned(s / 60), unsigned(s % 60));
  return out;
}

// ---- What the machine is doing ----

struct Machine {
  State state = State::NONE;
  bool power_known = false, power_on = false, photo = false;
  uint32_t heating_start = 0, ready_start = 0, sleep_at = 0;

  void hear(JsonObjectConst data) {
    const char *s = data["state"] | "";
    state = !*s                        ? State::NONE
            : !strcmp(s, "off")        ? State::OFF
            : !strcmp(s, "waking")     ? State::WAKING
            : !strcmp(s, "heating")    ? State::HEATING
            : !strcmp(s, "ready")      ? State::READY
            : !strcmp(s, "sleeping")   ? State::SLEEPING
                                       : State::AWAY;
    JsonObjectConst a = data["attributes"];
    heating_start = a["heating_start"] | 0u;
    ready_start = a["ready_start"] | 0u;
    sleep_at = a["sleep_at"] | 0u;
    photo = *(a["entity_picture"] | "") != 0;
    const char *p = data["entities"]["power"]["state"] | "";
    power_on = !strcmp(p, "on");
    power_known = power_on || !strcmp(p, "off");
  }
  // How much of the time to standby is left, 0 to 1; below 0 when nothing counts down.
  float left(uint32_t now) const {
    if (state != State::READY || !now || sleep_at <= ready_start || !ready_start) return -1;
    return now >= sleep_at ? 0 : std::min(1.0f, float(sleep_at - now) / float(sleep_at - ready_start));
  }
  std::string words(const tessera::Plugin *p) const {
    static const char *const KEYS[] = {"choose", "off", "waking", "heating", "ready", "sleeping", "away"};
    return p->text(KEYS[int(state)]);
  }
  std::string under(const tessera::Plugin *p, uint32_t now) const {
    switch (state) {
      case State::OFF: return p->text("off_hint");
      case State::WAKING: return p->text("waking_hint");
      case State::HEATING:
        return heating_start && now >= heating_start
                   ? tessera::fill(p->text("heating_for"), "time", count(now - heating_start)) : std::string();
      case State::READY:
        return sleep_at && now ? tessera::fill(p->text("sleeps_in"), "time", count(sleep_at > now ? sleep_at - now : 0))
                               : std::string(p->text("ready_hint"));
      case State::SLEEPING: return p->text("sleeping_hint");
      case State::AWAY: return p->text("away_hint");
      default: return "";
    }
  }
};

// ---- The drawn machine, where there is no photo ----

struct Drawing {
  static constexpr int N = 9;
  lv_obj_t *part[N]{};

  // In a box of 130 by 134: the head, the body, the group, the spout, the cup with its ear, the foot, two lamps.
  void make(lv_obj_t *parent, int x, int y, int w, int h) {
    static constexpr int16_t SHAPE[N][5] = {{5, 0, 120, 30, 8},  {15, 26, 100, 96, 6}, {45, 30, 40, 22, 4},
                                            {61, 50, 8, 16, 2},  {80, 84, 20, 20, 10}, {43, 80, 44, 36, 9},
                                            {0, 120, 130, 14, 6}, {18, 11, 8, 8, 4},   {32, 11, 8, 8, 4}};
    const int size = std::min(w * 134 / 130, h), left = x + (w - size * 130 / 134) / 2, top = y + (h - size) / 2;
    for (int i = 0; i < N; ++i) {
      const auto &s = SHAPE[i];
      part[i] = ui::block(parent, theme::TRACK);
      box(part[i], left + s[0] * size / 134, top + s[1] * size / 134, std::max(2, s[2] * size / 134),
          std::max(2, s[3] * size / 134));
      lv_obj_set_style_radius(part[i], s[4] * size / 134, 0);
    }
  }
  void show_all(bool on) {
    for (auto *p : part) show(p, on);
  }
  void paint(lv_color_t strong, lv_color_t ground, bool awake, Tone tone) {
    if (!part[0]) return;
    static constexpr uint8_t SHADE[N] = {150, 100, 190, 190, 20, 20, 170, 0, 0};
    for (int i = 0; i < N - 2; ++i) fill(part[i], lv_color_mix(strong, ground, awake ? SHADE[i] : SHADE[i] * 6 / 10));
    ui::set_fill(part[N - 2], tone, theme::TRACK);
    ui::set_fill(part[N - 1], tone, theme::TRACK);
  }
};

// ---- A key ----

struct Key {
  lv_obj_t *obj{}, *icon{}, *label{};
  int x = 0, y = 0, w = 0, h = 0;
  bool on = false;

  void make(lv_obj_t *parent, const char *glyph) {
    obj = ui::block(parent, theme::KEY);
    ui::takes_taps(obj);
    icon = ui::label(obj, Font::ICON_SMALL, theme::INK);
    ui::set_text(icon, glyph);
    label = ui::label(obj, Font::BODY_LARGE, theme::INK);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
  }
  void place(int x_, int y_, int w_, int h_) {
    if (x != x_ || y != y_ || w != w_ || h != h_) box(obj, x = x_, y = y_, w = w_, h = h_), said_.clear();
  }
  // The icon and the word in the middle together; the word alone where both do not fit, the icon alone without a word.
  void say(const std::string &word) {
    if (!said_.empty() && roomy::plain(said_) == word + "|") return;
    said_ = (word + "|").c_str();
    const int iw = ui::text_width(lv_label_get_text(icon), Font::ICON_SMALL), g = ui::px(8);
    Font f = Font::BODY_LARGE;
    if (ui::text_width(word, f) + ui::px(8) > w) f = Font::BODY;
    const int tw = word.empty() ? 0 : ui::text_width(word, f) + 2;
    const bool both = word.empty() || iw + g + tw + ui::px(12) <= w;
    int at = (w - (both ? iw + (tw ? g + tw : 0) : tw)) / 2;
    show(icon, both), show(label, !word.empty());
    box(icon, at, (h - lh(Font::ICON_SMALL)) / 2, iw + 2, lh(Font::ICON_SMALL));
    if (both) at += iw + g;
    ui::set_font(label, f);
    box(label, at, (h - lh(f)) / 2, std::max(1, tw), lh(f));
    ui::set_text(label, word);
  }
  void paint(bool strong, bool can, lv_color_t ground) {
    const lv_color_t full = ui::color(strong ? theme::ON_ACCENT : theme::INK);
    const lv_color_t face = strong ? ui::color(theme::ACCENT) : lv_color_mix(ui::color(theme::INK), ground, 26);
    fill(obj, face);
    const lv_color_t c = can ? full : lv_color_mix(full, face, 150);
    ink(icon, c), ink(label, c);
  }
  bool hit() const {
    const auto p = tessera::tap_point();
    const int slack = ui::mm(1);
    return on && p.x >= x - slack && p.x < x + w + slack && p.y >= y - slack && p.y < y + h + slack;
  }

 private:
  tessera::Text said_;   // what the key says, with a mark behind it: empty after a move
};

// ---- The face: the machine, its words, its bar and its keys, laid out by the room there is ----

class Face {
 public:
  void make(lv_obj_t *parent, const CoffeeMachine *plugin, const Setup &setup, int w, int h, Place place) {
    plugin_ = plugin, setup_ = setup, place_ = place;
    const bool large = ui::large();
    const int g = ui::px(large ? 10 : 5), lb = lh(Font::BODY);
    bar_h_ = ui::px(large ? 6 : 4);
    const bool named = place == Place::TILE && !setup.name.empty();
    const int key_h = std::max(ui::mm(8), lh(Font::BODY_LARGE) + ui::px(large ? 14 : 8));
    const int words = lh(Font::HEADLINE) + lb + g + bar_h_;
    const int least_pic = ui::px(large ? 84 : 50);

    // Made back to front: the machine, its photo, the veil over a photo of a machine at rest, then everything else.
    int px = 0, py = 0, pw = 0, ph = 0;
    int tx, ty, tw;
    if (w * 10 >= h * 14 && h >= words + g + key_h && w >= ui::px(large ? 300 : 220)) {          // lying down, with keys
      const int all = words + (named && h >= words + lb + 2 * g + key_h ? lb : 0) + 2 * g + key_h;
      pw = w * 42 / 100, ph = h;
      tx = pw + 2 * g, tw = w - tx, ty = std::max(0, (h - all) / 2);
      name_shown_ = named && h >= words + lb + 2 * g + key_h;
      key_y_ = std::min(h - key_h, ty + all - key_h), key_h_ = key_h, keys_x_ = tx, keys_w_ = tw;
    } else if (h >= words + 2 * g + key_h + least_pic && w >= ui::px(large ? 150 : 110)) {       // standing up, with keys
      name_shown_ = named && h >= words + 2 * g + key_h + least_pic + lb;
      ty = h - key_h - 2 * g - words - (name_shown_ ? lb : 0);
      pw = w, ph = ty - g;
      tx = 0, tw = w;
      key_y_ = h - key_h, key_h_ = key_h, keys_x_ = 0, keys_w_ = w;
    } else if (w * 10 >= h * 17) {                                                              // a strip: one round key
      const int side = std::max(ui::mm(8), std::min(ui::mm(10), h * 6 / 10));
      const bool key = w >= h + 2 * g + ui::px(large ? 150 : 90) + side;
      pw = std::min(h, w * 34 / 100), ph = h;
      tx = pw + ui::px(large ? 14 : 8), tw = w - tx - (key ? side + g : 0);
      if (key) round_ = true, keys_x_ = w - side, keys_w_ = side, key_y_ = (h - side) / 2, key_h_ = side;
      name_shown_ = named && h >= words + lb;
      ty = std::max(0, (h - words - (name_shown_ ? lb : 0)) / 2);
    } else {                                                                                    // one cell: no keys
      small_ = true;
      const int low = lh(Font::TITLE) + lb + ui::px(large ? 6 : 3) + bar_h_;
      tx = 0, tw = w, ty = std::max(0, h - low);
      if (ty >= ui::px(large ? 30 : 18)) pw = w, ph = ty - ui::px(large ? 4 : 2);
    }

    if (pw && ph) {
      drawing_.make(parent, px, py, pw, ph);
      if (ui::pictures()) {
        photo_ = ui::picture(parent, tessera::Placeholder::NONE);
        box(photo_, px, py, pw, ph);
        lv_obj_set_style_radius(photo_, 0, 0);
        veil_ = ui::block(parent, theme::CARD);
        box(veil_, px, py, pw, ph);
        lv_obj_set_style_radius(veil_, 0, 0);
        lv_obj_set_style_bg_opa(veil_, 140, 0);
        show(veil_, false);
      }
    }
    if (name_shown_) {
      name_ = ui::label(parent, Font::BODY, theme::MUTED);
      box(name_, tx, ty, tw, lb);
      ui::set_text(name_, setup.name.c_str());
      ty += lb;
    }
    // The dot and the state's word beside it.
    state_w_ = tw;
    const Font big = small_ ? Font::TITLE : Font::HEADLINE;
    const int dot = ui::px(large ? 12 : 8), step = dot + ui::px(large ? 8 : 5);
    dot_ = ui::block(parent, theme::TRACK);
    box(dot_, tx, ty + (lh(big) - dot) / 2, dot, dot);
    lv_obj_set_style_radius(dot_, LV_RADIUS_CIRCLE, 0);
    state_ = ui::label(parent, big, theme::INK);
    box(state_, tx + step, ty, tw - step, lh(big));
    state_big_ = big, state_w_ = tw - step, state_y_ = ty, state_x_ = tx + step;
    ty += lh(big);
    under_ = ui::label(parent, Font::BODY, theme::MUTED);
    box(under_, tx, ty, tw, lb);
    under_w_ = tw;
    ty += lb + (small_ ? ui::px(large ? 6 : 3) : g);
    bar_ = ui::block(parent, theme::TRACK);
    level_ = ui::block(parent, theme::ACCENT);
    bar_w_ = tw;
    box(bar_, tx, ty, tw, bar_h_), box(level_, tx, ty, tw, bar_h_);
    lv_obj_set_style_radius(bar_, LV_RADIUS_CIRCLE, 0), lv_obj_set_style_radius(level_, LV_RADIUS_CIRCLE, 0);
    if (key_h_) wake_.make(parent, ICON_WAKE), power_.make(parent, ICON_POWER);
  }

  void hear(JsonObjectConst data) {
    const State before = machine_.state;
    machine_.hear(data);
    if (before != machine_.state) armed_ = Act::NONE;
    if (!photo_) return;
    // The entity's own picture: the photo set in the integration, or with Home Assistant's `customize`.
    ui::set_picture(photo_, machine_.photo ? "entity:" + roomy::plain(setup_.status) : std::string(), tessera::Fit::CONTAIN);
    if (!machine_.photo) photo_here_ = false;
  }
  void on_picture(tessera::PictureState state) { photo_here_ = machine_.photo && state == tessera::PictureState::SHOWN; }

  void paint(uint32_t now) {
    const State s = machine_.state;
    if (armed_ != Act::NONE && millis() - armed_at_ > ASK_FOR_MS) armed_ = Act::NONE;
    // The dashboard card's glow: orange while it heats, green while it is ready.
    if (place_ == Place::TILE)
      ui::set_card_color(s == State::HEATING ? CardColor::ORANGE : s == State::READY ? CardColor::GREEN : CardColor::NONE);
    const lv_color_t strong = ui::color(theme::INK), ground = place_ == Place::TILE ? ui::card_color() : ui::color(theme::PAGE),
                     soft = lv_color_mix(strong, ground, 175);
    const Tone tone = s == State::READY ? Tone::GOOD : s == State::HEATING || s == State::WAKING ? Tone::BUSY : Tone::NORMAL;
    const bool awake = s == State::HEATING || s == State::READY || s == State::WAKING;

    drawing_.show_all(!photo_here_);
    drawing_.paint(strong, ground, awake, tone);
    fill(veil_, ground);
    show(veil_, photo_here_ && !awake);

    ui::set_fill(dot_, tone, s == State::SLEEPING ? theme::MARK_PURPLE : theme::MUTED);
    const std::string word = machine_.words(plugin_);
    Font f = state_big_;
    for (Font c : {Font::TITLE, Font::BODY})
      if (ui::text_width(word, f) > state_w_) f = c;
    ui::set_font(state_, f);
    lv_obj_set_y(state_, state_y_ + (lh(state_big_) - lh(f)) / 2);
    ui::set_text(state_, word);
    ink(state_, strong);
    std::string under = machine_.under(plugin_, now);
    if (ui::text_width(under, Font::BODY) > under_w_) {   // a short form of what counts, or nothing
      const uint32_t at = machine_.sleep_at, from = machine_.heating_start;
      under = s == State::READY && at > now && now ? count(at - now) : s == State::HEATING && from && now >= from ? count(now - from) : "";
    }
    ui::set_text(under_, under);
    ink(under_, soft), ink(name_, soft);

    const float left = machine_.left(now);
    show(bar_, left >= 0), show(level_, left > 0);
    if (left >= 0) {
      fill(bar_, lv_color_mix(strong, ground, 40));
      ui::set_fill(level_, Tone::GOOD, theme::ACCENT);
      const int long_ = std::max(bar_h_, int(left * bar_w_));
      if (long_ != level_w_) lv_obj_set_width(level_, level_w_ = long_);
    }
    if (key_h_) keys(ground);
  }

  // A tap: a key does its thing, and then it was that key's tap. False when it fell beside the keys.
  bool tap() {
    if (wake_.hit()) return press(Act::WAKE), true;
    if (power_.hit()) return press(Act::POWER), true;
    return false;
  }

 private:
  const CoffeeMachine *plugin_{};
  Setup setup_;
  Machine machine_;
  Place place_ = Place::TILE;
  Drawing drawing_;
  Key wake_, power_;
  lv_obj_t *photo_{}, *veil_{}, *name_{}, *dot_{}, *state_{}, *under_{}, *bar_{}, *level_{};
  Font state_big_ = Font::TITLE;
  int state_x_ = 0, state_y_ = 0, state_w_ = 0, under_w_ = 0, bar_w_ = 0, bar_h_ = 0, level_w_ = -1;
  int keys_x_ = 0, keys_w_ = 0, key_y_ = 0, key_h_ = 0;
  bool round_ = false, small_ = false, name_shown_ = false, photo_here_ = false;
  Act armed_ = Act::NONE;
  uint32_t armed_at_ = 0;

  bool can_power() const { return machine_.power_known && machine_.state != State::WAKING; }

  void keys(lv_color_t ground) {
    const State s = machine_.state;
    bool wake = !setup_.wake.empty() && s == State::SLEEPING;
    bool power = !setup_.power.empty() && machine_.power_known && s != State::NONE && s != State::AWAY;
    if (round_ && wake) power = false;   // room for one: what the machine needs now
    const int g = ui::px(ui::large() ? 10 : 6), count = wake + power, w = count == 2 ? (keys_w_ - g) / 2 : keys_w_;
    if (wake) wake_.place(keys_x_, key_y_, w, key_h_);
    if (power) power_.place(keys_x_ + (count == 2 ? w + g : 0), key_y_, count == 2 ? keys_w_ - w - g : w, key_h_);
    wake_.on = wake, power_.on = power;
    show(wake_.obj, wake), show(power_.obj, power);
    const bool ask_wake = armed_ == Act::WAKE, ask_power = armed_ == Act::POWER;
    if (wake) {
      wake_.say(round_ ? "" : plugin_->text(ask_wake ? "again" : "wake"));
      wake_.paint(true, true, ground);
    }
    if (power) {
      power_.say(round_ ? "" : plugin_->text(ask_power ? "again" : machine_.power_on ? "turn_off" : "turn_on"));
      power_.paint(!machine_.power_on || ask_power, can_power(), ground);
    }
    if (round_ && armed_ != Act::NONE) ui::set_text(under_, plugin_->text("again"));   // a round key has no word of its own
  }

  void press(Act act) {
    if (act == Act::POWER && !can_power()) return;
    // Waking and turning off cut the machine's power, so they ask first; turning it on does not.
    const bool cuts = act == Act::WAKE || machine_.power_on;
    if (cuts && setup_.ask && armed_ != act) {
      armed_ = act, armed_at_ = millis();
      return;
    }
    armed_ = Act::NONE;
    if (act == Act::WAKE) tessera::action("button.press", roomy::plain(setup_.wake));
    else tessera::wish(roomy::plain(setup_.power), tessera::Wish::ON_OFF, machine_.power_on ? "off" : "on");
  }
};

// ---- The tile and the card ----

class MachineTile : public tessera::Tile {
 public:
  explicit MachineTile(CoffeeMachine *plugin) : plugin_(plugin) {}

  void create(const tessera::TileContext &c) override {
    setup_.status = c.entity ? c.entity : "";
    setup_.wake = c.options["wake"] | "";
    setup_.power = c.options["power"] | "";
    setup_.ask = c.options["ask"] | true;
    setup_.name = c.name ? c.name : "";
    tile_ = c.tile;
    face_.make(c.parent, plugin_, setup_, c.width, c.height, Place::TILE);
  }
  void on_state(JsonObjectConst data) override { face_.hear(data); }
  void on_tick(uint32_t epoch) override { face_.paint(epoch); }
  void on_theme() override { face_.paint(tessera::epoch()); }
  void on_picture(lv_obj_t *, tessera::PictureState state) override {
    face_.on_picture(state);
    face_.paint(tessera::epoch());
  }
  void on_tap() override {
    if (face_.tap()) face_.paint(tessera::epoch());
    else if (!setup_.status.empty()) plugin_->open(setup_, tile_);
  }

 private:
  CoffeeMachine *plugin_;
  Setup setup_;
  int tile_ = -1;
  Face face_;
};

class MachineCard : public tessera::Card {
 public:
  MachineCard(CoffeeMachine *plugin, const Setup &setup) : plugin_(plugin), setup_(setup) {}

  void open(const tessera::CardContext &c) override {
    face_.make(c.parent, plugin_, setup_, c.width, c.height, Place::CARD);
    face_.paint(tessera::epoch());
  }
  void on_state(JsonObjectConst data) override { face_.hear(data), face_.paint(tessera::epoch()); }
  void on_tick(uint32_t epoch) override { face_.paint(epoch); }
  void on_theme() override { face_.paint(tessera::epoch()); }
  void on_picture(lv_obj_t *, tessera::PictureState state) override {
    face_.on_picture(state);
    face_.paint(tessera::epoch());
  }
  void on_tap() override {
    if (face_.tap()) face_.paint(tessera::epoch());
  }

 private:
  CoffeeMachine *plugin_;
  Setup setup_;
  Face face_;
};

// ---- The plugin ----

void CoffeeMachine::setup() {
  add_tile("machine", [this]() { return new MachineTile(this); });
  add_card("detail", [this]() { return new MachineCard(this, opening_); });
}

void CoffeeMachine::open(const Setup &setup, int tile) {
  opening_ = setup;
  tessera::open_card(plugin_id(), "detail", roomy::plain(setup.status), tile, setup.name.empty() ? text("title") : "");
}

}  // namespace esphome::coffee_machine
