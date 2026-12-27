/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <raylib.h>

#include "board.hpp"
#include "debug.hpp"
#include "layout.hpp"
#include "lettering.hpp"
#include "piece_art.hpp"
#include "search.hpp"
#include "sounds.hpp"

using std::string;

namespace consts {
   // The size of the window when it's opened, and the smallest one
   constexpr int winW = 576, winH = 640;
   constexpr int minW = 320, minH = 360;

   constexpr Color lastMoveColor  { 255, 205, 40, 110 };
   constexpr Color selectedColor  { 60, 150, 90, 170 };
   constexpr Color targetColor    { 25, 85, 60, 130 };
   constexpr Color checkColor     { 225, 50, 40, 180 };
   constexpr Color hoverColor     { 255, 205, 40, 130 };
   constexpr Color dimColor       { 20, 22, 26, 130 };
   constexpr Color boxColor       { 38, 40, 46, 255 }; // Around the board too
   constexpr Color textColor      { 240, 236, 226, 255 };
   constexpr Color scoreColor     { 190, 190, 186, 255 };
   constexpr Color keysColor      { 140, 144, 148, 255 };

   constexpr int minThinkingMs = 50;
   constexpr int maxThinkingMs = 60'000;
}

static const char* usage =
   "Usage: chess_gui [options]\n"
   "  --black          play with the black pieces\n"
   "  --time <ms>      thinking time of the engine for each move, from 50 to 60000 (default: 1000)\n"
   "  --fen <string>   start from another position\n"
   "  --no-sound       be quiet\n"
   "  -h, --help       display this message and exit\n"
   "\n"
   "Click on a piece and on its target, or drag it.\n"
   "Keys: U take back, N new game, S switch sides, F flip the board, +/- thinking time, Esc quit\n";

struct Options {
   Chess::PieceColor human = Chess::White;
   int thinking_ms = 1000;
   string fen = Chess::standard_chess;
   bool sound = true;
};

/*
  The engine thinks in its own thread, so that the window stays alive. Its
  answer is left here until the main loop picks it up.
*/
class Opponent {
public:
   ~Opponent() { cancel(); }

   void think(const Chess::Position& pos, int milliseconds) {
      cancel();
      thinking_ = true;
      Chess::SearchLimits limits;
      limits.movetime = std::chrono::milliseconds{ milliseconds };
      // These functions are called from the search thread: nothing of raylib can be
      // used in them, not even TextFormat(), which writes to a shared buffer
      engine_.start(pos, limits,
         [this, side = pos.side_to_move()](const Chess::SearchInfo& info) {
            string score = Chess::describe_score(info.score, side);
            if (!Chess::is_mate_score(info.score)) score += " (depth " + std::to_string(info.depth) + ")";
            std::lock_guard<std::mutex> lock{ mutex_ };
            score_ = std::move(score);
         },
         [this](const Chess::SearchResult& result) {
            std::lock_guard<std::mutex> lock{ mutex_ };
            answer_ = result.best;
         }
      );
   }
   // Forget the current search and its answer
   void cancel() {
      engine_.stop();
      engine_.wait();
      answer_.reset();
      thinking_ = false;
   }
   void new_game() {
      forget();
      engine_.clear();
   }
   // The score belongs to a position that isn't on the board anymore
   void forget() {
      cancel();
      score_.clear();
   }

   bool is_thinking() const { return thinking_; }
   std::optional<Chess::Move> take_answer() {
      std::lock_guard<std::mutex> lock{ mutex_ };
      const auto res = answer_;
      answer_.reset();
      if (res) thinking_ = false;
      return res;
   }
   string score() {
      std::lock_guard<std::mutex> lock{ mutex_ };
      return score_;
   }

private:
   // Only used by the main thread
   bool thinking_ = false;

   std::mutex mutex_;
   std::optional<Chess::Move> answer_;
   string score_;
   // Last, to be destroyed first: its thread uses the other members
   Chess::Engine engine_{ 32 };
};

// The texture is unloaded by the owner: it has to happen before the window is closed
static void replace_texture(Texture2D& texture, Chess::Bitmap bitmap) {
   UnloadTexture(texture);
   texture = LoadTextureFromImage({ bitmap.rgba.data(), bitmap.width, bitmap.height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 });
   SetTextureFilter(texture, TEXTURE_FILTER_BILINEAR);
}

// Texts of a certain height
class Lettering {
public:
   void set_height(int height);
   void draw(const string& text, int x, int y, Color color) const;
   int width(const string& text) const { return Chess::text_width(text, height_); }
   void unload() { UnloadTexture(texture_); }

private:
   Texture2D texture_{};
   int height_ = 0;
   std::vector<int> starts_; // Of each character in the texture
};

struct Resources {
   // Ordered as Chess::PieceBBIndex
   std::array<Texture2D, 12> pieces{};
   Texture2D dot{};
   int square = 0; // The size of the pictures above
   Lettering text, label;
   std::array<Sound, Chess::SoundEffectNum> sounds{};
   bool sound = false;

   bool draw_pieces(int size);
   void make_sounds();
   void unload();
   void play(Chess::SoundEffect effect) const { if (sound) PlaySound(sounds[effect]); }
};

class Gui {
public:
   Gui(const Options& options, Resources& res);
   void update();
   void draw();

private:
   void update_layout();
   Vector2 sq_to_v(Chess::Square sq) const;
   Chess::Square v_to_sq(Vector2 v) const;

   void restart();
   void handle_keys();
   void handle_mouse();
   Rectangle promotion_box(int i) const;
   void choose_promotion();
   void try_move(Chess::Square from, Chess::Square to);
   void play(Chess::Move m);
   void take_back();
   void play_engine();
   bool human_to_move() const { return b.get_state() == Chess::Playing && b.side_to_move() == human; }

   string status() const;
   void draw_board() const;
   void draw_square(Chess::Square sq, Color color) const;
   void draw_targets() const;
   void draw_picture(const Texture2D& picture, Vector2 v, Color tint) const;
   void draw_promotion() const;
   void draw_centered_box(const string& text) const;
   void draw_status();

   Options options;
   Resources& res;
   Chess::Layout layout;
   Chess::Board b;
   Opponent opponent;
   Chess::PieceColor human;
   bool flipped;
   // Saves the piece to move
   Chess::Square from = Chess::NoSquare;
   bool dragging = false;
   // A promotion waiting for the choice of the piece
   Chess::Square promotion_from = Chess::NoSquare;
   Chess::Square promotion_to = Chess::NoSquare;
};

static constexpr std::array<Chess::PieceType, 4> promotions { Chess::Queen, Chess::Rook, Chess::Bishop, Chess::Knight };
static constexpr std::array<int, 4> promotion_keys { KEY_Q, KEY_R, KEY_B, KEY_N };

static Color to_color(Chess::Rgb c) { return { c.r, c.g, c.b, 255 }; }

void Lettering::set_height(int height) {
   if (height == height_) return;
   height_ = height;
   replace_texture(texture_, Chess::render_alphabet(height));
   starts_ = { 0 };
   for (const char c: Chess::alphabet()) starts_.push_back(starts_.back() + Chess::char_width(c, height));
}

void Lettering::draw(const string& text, int x, int y, Color color) const {
   for (const char c: text) {
      const size_t i = Chess::alphabet_index(c);
      const int width = starts_[i + 1] - starts_[i];
      DrawTextureRec(texture_, { float(starts_[i]), 0, float(width), float(height_) }, { float(x), float(y) }, color);
      x += width;
   }
}

bool Resources::draw_pieces(int size) {
   if (size == square) return true;
   square = size;
   bool ok = true;
   for (size_t i = 0; i < pieces.size(); ++i) {
      const auto piece = Chess::PieceBBIndex(i);
      replace_texture(pieces[i], Chess::render_piece(Chess::type_of(piece), Chess::color_of(piece), size));
      ok = ok && pieces[i].id != 0;
   }
   replace_texture(dot, Chess::render_dot(size));
   return ok;
}

void Resources::make_sounds() {
   InitAudioDevice();
   sound = IsAudioDeviceReady();
   if (!sound) return;
   for (size_t i = 0; i < sounds.size(); ++i) {
      std::vector<int16_t> samples = Chess::make_sound(Chess::SoundEffect(i));
      sounds[i] = LoadSoundFromWave({ unsigned(samples.size()), Chess::sound_rate, 16, 1, samples.data() });
   }
}

void Resources::unload() {
   for (const Texture2D& texture: pieces) UnloadTexture(texture);
   UnloadTexture(dot);
   text.unload();
   label.unload();
   if (sound) {
      for (const Sound& s: sounds) UnloadSound(s);
      CloseAudioDevice();
   }
}

Gui::Gui(const Options& options, Resources& res)
   : options{ options }, res{ res }, layout{ GetScreenWidth(), GetScreenHeight() }, b{ options.fen },
     human{ options.human }, flipped{ options.human == Chess::Black }
{
   res.play(Chess::StartSound);
}

void Gui::update_layout() {
   layout = Chess::Layout{ GetScreenWidth(), GetScreenHeight() };
   res.text.set_height(layout.text);
   res.label.set_height(layout.label);
   // This one takes longer: the old pictures are scaled until the window has its final size
   if (!IsWindowResized()) res.draw_pieces(layout.square);
}

Vector2 Gui::sq_to_v(Chess::Square sq) const {
   int file = Chess::get_file(sq);
   int rank = 7 - Chess::get_rank(sq);
   if (flipped) file = 7 - file, rank = 7 - rank;
   return { float(layout.left + file * layout.square), float(layout.top + rank * layout.square) };
}

Chess::Square Gui::v_to_sq(Vector2 v) const {
   const int x = int(v.x) - layout.left, y = int(v.y) - layout.top;
   if (x < 0 || y < 0 || x >= layout.board_size() || y >= layout.board_size()) return Chess::NoSquare;
   int file = x / layout.square;
   int rank = 7 - y / layout.square;
   if (flipped) file = 7 - file, rank = 7 - rank;
   return Chess::make_square(file, rank);
}

void Gui::restart() {
   opponent.new_game();
   b.load_fen(options.fen);
   from = promotion_from = promotion_to = Chess::NoSquare;
   dragging = false;
   res.play(Chess::StartSound);
}

void Gui::play(Chess::Move m) {
   const bool capture = b.position().is_capture(m);
   if (b.make_move(m) != Chess::NoErr) return;
   from = Chess::NoSquare;
   dragging = false;
   if (b.get_state() != Chess::Playing) res.play(Chess::EndSound);
   else if (b.in_check()) res.play(Chess::CheckSound);
   else if (m.type() == Chess::Castling) res.play(Chess::CastleSound);
   else res.play(capture ? Chess::CaptureSound : Chess::MoveSound);
}

void Gui::try_move(Chess::Square from, Chess::Square to) {
   if (b.is_promotion(from, to)) {
      promotion_from = from;
      promotion_to = to;
      return;
   }
   for (const Chess::Move m: b.get_moves()) {
      if (m.from() == from && m.to() == to) {
         play(m);
         return;
      }
   }
}

// Go back to the previous choice of the human
void Gui::take_back() {
   opponent.forget();
   from = promotion_from = promotion_to = Chess::NoSquare;
   dragging = false;
   do {
      if (b.unmake_move() != Chess::NoErr) break;
   } while (b.side_to_move() != human);
}

void Gui::handle_keys() {
   if (IsKeyPressed(KEY_F)) flipped = !flipped;
   if (IsKeyPressed(KEY_U)) take_back();
   if (IsKeyPressed(KEY_N)) restart();
   if (IsKeyPressed(KEY_S)) {
      opponent.cancel();
      from = Chess::NoSquare;
      dragging = false;
      human = ~human;
   }
   if (IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD)) options.thinking_ms *= 2;
   if (IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT)) options.thinking_ms /= 2;
   options.thinking_ms = std::clamp(options.thinking_ms, consts::minThinkingMs, consts::maxThinkingMs);
}

void Gui::handle_mouse() {
   if (!human_to_move()) return;
   const Chess::Square sq = v_to_sq(GetMousePosition());
   if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
      if (b.get_piece_color(sq) == human) {
         // Clicking twice on the same piece puts it down
         dragging = from != sq;
         from = dragging ? sq : Chess::NoSquare;
      }
      else if (from != Chess::NoSquare) {
         try_move(from, sq);
         from = Chess::NoSquare;
      }
   }
   if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && dragging) {
      dragging = false;
      if (sq != from && b.is_valid_move(from, sq)) {
         try_move(from, sq);
         from = Chess::NoSquare;
      }
   }
}

Rectangle Gui::promotion_box(int i) const {
   const float size = float(layout.square);
   return { layout.left + (2 + i) * size, layout.top + 3.5f * size, size, size };
}

void Gui::choose_promotion() {
   std::optional<Chess::PieceType> choice;
   for (int i = 0; i < 4; ++i) {
      if (IsKeyPressed(promotion_keys[i])) choice = promotions[i];
      if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), promotion_box(i))) {
         choice = promotions[i];
      }
   }
   if (choice) {
      play({ promotion_from, promotion_to, Chess::Promotion, *choice });
      promotion_from = promotion_to = Chess::NoSquare;
   }
   else if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
      // Clicking elsewhere cancels the move
      promotion_from = promotion_to = Chess::NoSquare;
   }
}

void Gui::play_engine() {
   if (b.get_state() != Chess::Playing || b.side_to_move() == human) return;
   if (!opponent.is_thinking()) {
      opponent.think(b.position(), options.thinking_ms);
   }
   else if (const auto answer = opponent.take_answer()) {
      play(*answer);
   }
}

void Gui::update() {
   update_layout();
   // N and other keys have another meaning while choosing a piece
   if (promotion_from != Chess::NoSquare) {
      choose_promotion();
      return;
   }
   handle_keys();
   handle_mouse();
   play_engine();
}

string Gui::status() const {
   const bool white = b.side_to_move() == Chess::White;
   if (b.get_state() == Chess::Checkmate) return white ? "Checkmate, black wins" : "Checkmate, white wins";
   switch (b.get_draw_reason()) {
      case Chess::Stalemate:            return "Draw: stalemate";
      case Chess::FiftyMoveRule:        return "Draw: 50 moves without progress";
      case Chess::Repetition:           return "Draw: threefold repetition";
      case Chess::InsufficientMaterial: return "Draw: insufficient material";
      case Chess::NoDraw:               break;
   }
   if (b.side_to_move() != human) return "Thinking...";
   return string(b.in_check() ? "Check! " : "") + "Your turn (" + (white ? "white)" : "black)");
}

void Gui::draw_board() const {
   const int size = layout.square, gap = size / 24 + 1;
   for (int row = 0; row < 8; ++row) {
      for (int column = 0; column < 8; ++column) {
         const bool light = (row + column) % 2 == 0;
         const Color label_color = to_color(light ? Chess::dark_square : Chess::light_square);
         const int x = layout.left + column * size, y = layout.top + row * size;
         DrawRectangle(x, y, size, size, to_color(light ? Chess::light_square : Chess::dark_square));
         // The names of the ranks and of the files are in a corner, out of the way of the pieces
         if (column == 0) res.label.draw(string(1, char(flipped ? '1' + row : '8' - row)), x + gap, y, label_color);
         if (row == 7) {
            const string file(1, char(flipped ? 'h' - column : 'a' + column));
            res.label.draw(file, x + size - gap - res.label.width(file), y + size - layout.label, label_color);
         }
      }
   }
}

void Gui::draw_square(Chess::Square sq, Color color) const {
   const Vector2 v = sq_to_v(sq);
   DrawRectangle(int(v.x), int(v.y), layout.square, layout.square, color);
}

// A dot on the squares where the selected piece can go, a frame around what it can take
void Gui::draw_targets() const {
   for (const Chess::Square sq: b.get_possible_moves(from)) {
      const Vector2 v = sq_to_v(sq);
      const float size = float(layout.square);
      if (b.is_capture(from, sq)) DrawRectangleLinesEx({ v.x, v.y, size, size }, float(1 + layout.square / 14), consts::targetColor);
      else draw_picture(res.dot, v, consts::targetColor);
   }
}

void Gui::draw_picture(const Texture2D& picture, Vector2 v, Color tint) const {
   const float from = float(res.square), to = float(layout.square);
   DrawTexturePro(picture, { 0, 0, from, from }, { v.x, v.y, to, to }, { 0, 0 }, 0, tint);
}

void Gui::draw_promotion() const {
   DrawRectangle(layout.left, layout.top, layout.board_size(), layout.board_size(), consts::dimColor);
   const Rectangle first = promotion_box(0);
   const float border = first.width / 10;
   DrawRectangleRec({ first.x - border, first.y - border, 4 * first.width + 2 * border, first.height + 2 * border }, consts::boxColor);
   for (int i = 0; i < 4; ++i) {
      const Rectangle box = promotion_box(i);
      DrawRectangleRec(box, to_color(Chess::light_square));
      if (CheckCollisionPointRec(GetMousePosition(), box)) DrawRectangleRec(box, consts::hoverColor);
      draw_picture(res.pieces[Chess::piece_index(human, promotions[i])], { box.x, box.y }, WHITE);
   }
}

void Gui::draw_centered_box(const string& text) const {
   const int width = res.text.width(text), padding = layout.text;
   const int x = layout.left + (layout.board_size() - width) / 2, y = layout.top + (layout.board_size() - layout.text) / 2;
   DrawRectangle(x - padding, y - padding, width + 2 * padding, layout.text + 2 * padding, consts::boxColor);
   res.text.draw(text, x, y, consts::textColor);
}

void Gui::draw_status() {
   const int left = layout.left + layout.margin, right = layout.right() - layout.margin;
   const string score = b.get_state() == Chess::Playing ? opponent.score() : "";
   res.text.draw(status(), left, layout.first_line(), consts::textColor);
   res.text.draw(score, right - res.text.width(score), layout.first_line(), consts::scoreColor);
   res.text.draw(Chess::keys_line(options.thinking_ms), left, layout.second_line(), consts::keysColor);
}

void Gui::draw() {
   BeginDrawing();
   ClearBackground(consts::boxColor);
   draw_board();

   if (!b.move_history().empty()) {
      draw_square(b.move_history().back().from(), consts::lastMoveColor);
      draw_square(b.move_history().back().to(), consts::lastMoveColor);
   }
   if (b.in_check()) draw_square(b.position().king_square(b.side_to_move()), consts::checkColor);
   // Highlight selected piece
   if (from != Chess::NoSquare) {
      draw_square(from, consts::selectedColor);
      draw_targets();
   }

   for (Chess::Bitboard bb = b.all_pieces(); bb; ) {
      const Chess::Square sq = Chess::pop_lsb(bb);
      if (!(dragging && sq == from)) draw_picture(res.pieces[b.get_pieceBB_index(sq)], sq_to_v(sq), WHITE);
   }
   if (dragging) {
      const Vector2 mouse = GetMousePosition();
      const float half = float(layout.square / 2);
      draw_picture(res.pieces[b.get_pieceBB_index(from)], { mouse.x - half, mouse.y - half }, WHITE);
   }

   if (promotion_from != Chess::NoSquare) draw_promotion();
   else if (b.get_state() != Chess::Playing) draw_centered_box(status());
   draw_status();
   EndDrawing();
}

static bool parse_options(int argc, char** argv, Options& options) {
   for (int i = 1; i < argc; ++i) {
      const string arg = argv[i];
      const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
      if (arg == "--black") options.human = Chess::Black;
      else if (arg == "--no-sound") options.sound = false;
      else if (arg == "--fen" && value) {
         options.fen = value;
         ++i;
      }
      else if (arg == "--time" && value) {
         const char* end = value + string(value).size();
         const auto [last, error] = std::from_chars(value, end, options.thinking_ms);
         if (error != std::errc{} || last != end
            || options.thinking_ms < consts::minThinkingMs || options.thinking_ms > consts::maxThinkingMs
         ) {
            std::cerr << "Invalid time " << Chess::quote(value) << '\n';
            return false;
         }
         ++i;
      }
      else {
         std::cerr << "Unexpected argument " << Chess::quote(arg) << "\n\n" << usage;
         return false;
      }
   }
   try {
      Chess::Board{ options.fen };
   }
   catch (const Chess::FenError& e) {
      std::cerr << "Invalid fen string: " << e.what() << '\n';
      return false;
   }
   return true;
}

// Without a screen or without OpenGL, InitWindow() of raylib 5.5 goes on after one
// of its steps has failed, and crashes: these warnings are the only occasion to
// stop before that
static void log_opening(int, const char* text, va_list args) {
   char buffer[512];
   std::vsnprintf(buffer, sizeof buffer, text, args);
   const string message = buffer;
   std::cerr << message << '\n';
   // The numbers are the errors of GLFW about OpenGL: it isn't available, not in
   // this version, or not with these colors
   for (const char* fatal: { "Failed to initialize", "Error: 65542", "Error: 65543", "Error: 65545" }) {
      if (message.find(fatal) == string::npos) continue;
      std::cerr << "Can't open a window\n";
      std::exit(1);
   }
}

int main(int argc, char** argv) {
   for (int i = 1; i < argc; ++i) {
      if (string(argv[i]) == "-h" || string(argv[i]) == "--help") {
         std::cout << usage;
         return 0;
      }
   }
   Options options;
   if (!parse_options(argc, argv, options)) return 1;

   SetTraceLogLevel(LOG_WARNING);
   SetTraceLogCallback(log_opening);
   SetConfigFlags(FLAG_WINDOW_RESIZABLE);
   InitWindow(consts::winW, consts::winH, "Chess");
   SetTraceLogCallback(nullptr);
   if (!IsWindowReady()) {
      std::cerr << "Can't open a window\n";
      return 1;
   }
   SetWindowMinSize(consts::minW, consts::minH);
   SetTargetFPS(60);

   Resources res;
   if (!res.draw_pieces(Chess::Layout{ consts::winW, consts::winH }.square)) {
      std::cerr << "The pieces can't be drawn\n";
      CloseWindow();
      return 1;
   }
   if (options.sound) res.make_sounds();
   {
      Gui gui{ options, res };
      while (!WindowShouldClose()) {
         gui.update();
         gui.draw();
      }
   }
   res.unload();
   CloseWindow();
   return 0;
}
