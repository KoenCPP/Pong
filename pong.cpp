// Pong with raylib. Paddle, Ball, Controller (human / CPU / Godmode AI), Game, Renderer.
// Build: cl /std:c++latest /EHsc pong.cpp /I<vcpkg>\include /link /LIBPATH:<vcpkg>\lib raylib.lib

#include "raylib.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

constexpr int   SCREEN_W = 800;
constexpr int   SCREEN_H = 600;

constexpr float PADDLE_W       = 12.0f;
constexpr float PADDLE_H       = 90.0f;
constexpr float PADDLE_MARGIN  = 24.0f;
constexpr float PADDLE_START_Y = (SCREEN_H - PADDLE_H) / 2.0f;

constexpr float PLAYER_SPEED  = 480.0f;
constexpr float AI_SPEED      = 360.0f;
constexpr float AI_DEADZONE   = 8.0f;

constexpr float BALL_RADIUS      = 8.0f;
constexpr float BALL_START_SPD   = 400.0f;
constexpr float BALL_SPEEDUP     = 1.05f;
constexpr float BALL_MAX_SPD     = 20000.0f;
constexpr float MAX_BOUNCE_ANGLE = 60.0f * DEG2RAD;

constexpr int   WIN_SCORE = 10;

enum class Phase  { Menu, Playing, GameOver };
enum class Side   { Left, Right };
enum class Driver { Human, BasicAI, Godmode };

// One lobby row: who drives the paddle and, for a human, with which keys.
struct Slot {
    Driver driver;
    int    upKey;
    int    downKey;
};

struct Mode {
    Slot left;
    Slot right;
};

constexpr const char* driverName(Driver d) {
    switch (d) {
        case Driver::Human:   return "Human";
        case Driver::BasicAI: return "CPU";
        case Driver::Godmode: return "Godmode";
    }
    return "?";
}

constexpr Driver cycleDriver(Driver d, int step) {
    constexpr int n = 3;
    int i = (static_cast<int>(d) + step) % n;
    if (i < 0) i += n;
    return static_cast<Driver>(i);
}

std::string keyToString(int key) {
    if (key >= KEY_A && key <= KEY_Z)
        return std::string(1, static_cast<char>('A' + (key - KEY_A)));
    if (key >= KEY_ZERO && key <= KEY_NINE)
        return std::string(1, static_cast<char>('0' + (key - KEY_ZERO)));
    if (key >= KEY_KP_0 && key <= KEY_KP_9)
        return "Num " + std::to_string(key - KEY_KP_0);
    switch (key) {
        case KEY_LEFT:          return "Left";
        case KEY_RIGHT:         return "Right";
        case KEY_UP:            return "Up";
        case KEY_DOWN:          return "Down";
        case KEY_SPACE:         return "Space";
        case KEY_ENTER:         return "Enter";
        case KEY_KP_ENTER:      return "Num Enter";
        case KEY_BACKSPACE:     return "Backspace";
        case KEY_COMMA:         return ",";
        case KEY_PERIOD:        return ".";
        case KEY_SLASH:         return "/";
        case KEY_SEMICOLON:     return ";";
        case KEY_APOSTROPHE:    return "'";
        case KEY_LEFT_BRACKET:  return "[";
        case KEY_RIGHT_BRACKET: return "]";
        case KEY_MINUS:         return "-";
        case KEY_EQUAL:         return "=";
        case KEY_LEFT_SHIFT:    return "L Shift";
        case KEY_RIGHT_SHIFT:   return "R Shift";
        case KEY_LEFT_CONTROL:  return "L Ctrl";
        case KEY_RIGHT_CONTROL: return "R Ctrl";
        case KEY_LEFT_ALT:      return "L Alt";
        case KEY_RIGHT_ALT:     return "R Alt";
        case KEY_KP_ADD:        return "Num +";
        case KEY_KP_SUBTRACT:   return "Num -";
        default:                break;
    }
    return "Key " + std::to_string(key);
}

// ---------------------------------------------------------------------------
// Paddle
// ---------------------------------------------------------------------------

class Paddle {
public:
    Paddle(float x, float y, float w, float h) : rect_{x, y, w, h} {}

    void moveBy(float dy) { rect_.y += dy; }
    void resetTo(float y) { rect_.y = y;  }
    void scorePoint()     { ++score_;     }
    void resetScore()     { score_ = 0;   }

    void clampInside(float minY, float maxY) {
        if (rect_.y < minY) rect_.y = minY;
        if (rect_.y + rect_.height > maxY) rect_.y = maxY - rect_.height;
    }

    Rectangle rect()    const { return rect_; }
    float     centerY() const { return rect_.y + rect_.height / 2.0f; }
    float     halfH()   const { return rect_.height / 2.0f; }
    int       score()   const { return score_; }

private:
    Rectangle rect_;
    int       score_ = 0;
};

// ---------------------------------------------------------------------------
// Ball
// ---------------------------------------------------------------------------

class Ball {
public:
    Ball(float x, float y, float r) : pos_{x, y}, vel_{0, 0}, radius_(r) {}

    void step(float dt) {
        pos_.x += vel_.x * dt;
        pos_.y += vel_.y * dt;
    }

    void reflectVerticalWalls(float minY, float maxY) {
        if (pos_.y - radius_ < minY) {
            pos_.y = minY + radius_;
            vel_.y = -vel_.y;
        } else if (pos_.y + radius_ > maxY) {
            pos_.y = maxY - radius_;
            vel_.y = -vel_.y;
        }
    }

    // Rebound angle depends on where the ball hits the paddle. dir: +1 off the
    // left paddle, -1 off the right one.
    void reflectOffPaddle(const Paddle& p, int dir) {
        float rel = (pos_.y - p.centerY()) / p.halfH();
        if (rel >  1.0f) rel =  1.0f;
        if (rel < -1.0f) rel = -1.0f;
        float angle = rel * MAX_BOUNCE_ANGLE;

        float speed = std::sqrt(vel_.x * vel_.x + vel_.y * vel_.y) * BALL_SPEEDUP;
        if (speed > BALL_MAX_SPD) speed = BALL_MAX_SPD;

        vel_.x = std::cos(angle) * speed * static_cast<float>(dir);
        vel_.y = std::sin(angle) * speed;

        // Push clear of the paddle so the collision cannot re-trigger next step.
        if (dir > 0) pos_.x = p.rect().x + p.rect().width + radius_;
        else         pos_.x = p.rect().x - radius_;
    }

    bool collidesWith(const Paddle& p) const {
        return CheckCollisionCircleRec(pos_, radius_, p.rect());
    }

    void serveFromCenter(int dir) {
        pos_   = { SCREEN_W / 2.0f, SCREEN_H / 2.0f };
        float ys = (GetRandomValue(0, 1) == 0) ? -1.0f : 1.0f;
        float a  = GetRandomValue(10, 35) * DEG2RAD * ys;
        vel_.x = std::cos(a) * BALL_START_SPD * static_cast<float>(dir);
        vel_.y = std::sin(a) * BALL_START_SPD;
    }

    Vector2 pos()    const { return pos_;    }
    Vector2 vel()    const { return vel_;    }
    float   radius() const { return radius_; }

private:
    Vector2 pos_;
    Vector2 vel_;
    float   radius_;
};

// ---------------------------------------------------------------------------
// Controllers. The AIs borrow pointers to objects Game owns and outlives them.
// ---------------------------------------------------------------------------

class Controller {
public:
    virtual ~Controller() = default;
    virtual void update(Paddle& self, float dt) = 0;
};

// Move the paddle centre toward target_y by at most max_step.
void chaseY(Paddle& p, float target_y, float max_step, float deadzone = 0.0f) {
    const float diff = target_y - p.centerY();
    if (std::fabs(diff) <= deadzone) return;
    p.moveBy(std::clamp(diff, -max_step, max_step));
}

bool ballIncoming(const Ball& b, Side s) {
    return s == Side::Right ? b.vel().x > 0 : b.vel().x < 0;
}

class HumanController : public Controller {
public:
    HumanController(int upKey, int downKey) : up_(upKey), down_(downKey) {}

    void update(Paddle& self, float dt) override {
        if (IsKeyDown(up_))   self.moveBy(-PLAYER_SPEED * dt);
        if (IsKeyDown(down_)) self.moveBy( PLAYER_SPEED * dt);
    }

private:
    int up_, down_;
};

// Follows the ball while it approaches, waits while it moves away.
class BasicAIController : public Controller {
public:
    BasicAIController(const Ball& ball, Side side) : ball_(&ball), side_(side) {}

    void update(Paddle& self, float dt) override {
        if (!ballIncoming(*ball_, side_)) return;
        chaseY(self, ball_->pos().y, AI_SPEED * dt, AI_DEADZONE);
    }

private:
    const Ball* ball_;
    Side        side_;
};

// Predicts the impact point and aims the return just past the opponent's reach.
class GodmodeAIController : public Controller {
public:
    GodmodeAIController(const Ball& ball, const Paddle& opponent, Side side)
        : ball_(&ball), opponent_(&opponent), side_(side) {}

    void update(Paddle& self, float dt) override {
        if (!ballIncoming(*ball_, side_)) {
            chaseY(self, SCREEN_H / 2.0f, AI_SPEED * dt, AI_DEADZONE);
            return;
        }

        const Rectangle me  = self.rect();
        const Rectangle opp = opponent_->rect();
        const float r       = ball_->radius();
        const float contact_x = (side_ == Side::Right) ? me.x - r
                                                        : me.x + me.width + r;
        const float gap       = (side_ == Side::Right) ? me.x - (opp.x + opp.width)
                                                        : opp.x - (me.x + me.width);

        // Where the ball meets our face, with wall bounces folded in.
        const float minY  = r;
        const float maxY  = SCREEN_H - r;
        const float range = maxY - minY;

        float t_to_reach  = (contact_x - ball_->pos().x) / ball_->vel().x;
        float predicted_y = ball_->pos().y + ball_->vel().y * t_to_reach;
        float m           = std::fmod(predicted_y - minY, 2.0f * range);
        if (m < 0)        m += 2.0f * range;
        if (m > range)    m  = 2.0f * range - m;
        predicted_y = minY + m;

        // How far the opponent can move before the return arrives; aim past it.
        float incoming_speed = std::sqrt(ball_->vel().x * ball_->vel().x +
                                         ball_->vel().y * ball_->vel().y);
        float return_speed   = std::fmin(incoming_speed * BALL_SPEEDUP, BALL_MAX_SPD);
        float travel_dist    = gap - 2.0f * r;
        float t_return       = travel_dist / return_speed;
        float reach          = PLAYER_SPEED * t_return;

        float halfH_O    = opponent_->halfH();
        float opp_center = opponent_->centerY();
        float target_y;
        if (opp_center < SCREEN_H / 2.0f) {
            target_y = opp_center + reach + halfH_O + 2.0f;
            if (target_y > maxY) target_y = maxY;
        } else {
            target_y = opp_center - reach - halfH_O - 2.0f;
            if (target_y < minY) target_y = minY;
        }

        // Rebound angle needed for that target, as a hit position on our paddle.
        float slope = (target_y - predicted_y) / travel_dist;
        float rel   = std::atan(slope) / MAX_BOUNCE_ANGLE;
        if (rel >  0.9f) rel =  0.9f;
        if (rel < -0.9f) rel = -0.9f;

        float aim_offset    = rel * self.halfH();
        float target_center = predicted_y - aim_offset;
        chaseY(self, target_center, AI_SPEED * dt);
    }

private:
    const Ball*   ball_;
    const Paddle* opponent_;
    Side          side_;
};

std::unique_ptr<Controller> makeController(const Slot& s, Side side,
                                           const Ball& ball, const Paddle& opponent) {
    switch (s.driver) {
        case Driver::Human:   return std::make_unique<HumanController>(s.upKey, s.downKey);
        case Driver::BasicAI: return std::make_unique<BasicAIController>(ball, side);
        case Driver::Godmode: return std::make_unique<GodmodeAIController>(ball, opponent, side);
    }
    std::unreachable();
}

// ---------------------------------------------------------------------------
// Game: owns paddles, ball and controllers; runs the lobby, match and scoring.
// ---------------------------------------------------------------------------

class Game {
public:
    struct Lobby {
        enum class Bind { None, Up, Down };
        Side selected = Side::Left;
        Bind bind     = Bind::None;
    };

    Game() = default;
    Game(const Game&)            = delete;   // controllers point into this object
    Game& operator=(const Game&) = delete;

    void update(float dt) {
        switch (phase_) {
            case Phase::Menu:     updateMenu();      break;
            case Phase::Playing:  updatePlaying(dt); break;
            case Phase::GameOver: updateGameOver();  break;
        }
    }

    const Paddle&      left()       const { return left_;        }
    const Paddle&      right()      const { return right_;       }
    const Ball&        ball()       const { return ball_;        }
    Phase              phase()      const { return phase_;       }
    const Mode&        mode()       const { return mode_;        }
    const Lobby&       lobby()      const { return lobby_;       }
    const std::string& endMessage() const { return end_message_; }

private:
    void updateMenu() {
        Slot& row = (lobby_.selected == Side::Left) ? mode_.left : mode_.right;

        if (lobby_.bind != Lobby::Bind::None) {   // capturing a key; Tab cancels
            const int key = GetKeyPressed();
            if (key == 0) return;
            if (key == KEY_TAB) { lobby_.bind = Lobby::Bind::None; return; }
            if (lobby_.bind == Lobby::Bind::Up) {
                row.upKey   = key;
                lobby_.bind = Lobby::Bind::Down;
            } else {
                row.downKey = key;
                lobby_.bind = Lobby::Bind::None;
            }
            return;
        }

        if (IsKeyPressed(KEY_UP)   || IsKeyPressed(KEY_W) ||
            IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S))
            lobby_.selected = (lobby_.selected == Side::Left) ? Side::Right : Side::Left;

        if (IsKeyPressed(KEY_LEFT))  row.driver = cycleDriver(row.driver, -1);
        if (IsKeyPressed(KEY_RIGHT)) row.driver = cycleDriver(row.driver, +1);

        if (IsKeyPressed(KEY_TAB) && row.driver == Driver::Human)
            lobby_.bind = Lobby::Bind::Up;

        if (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))
            startMatch(mode_);
    }

    void updateGameOver() {
        if (IsKeyPressed(KEY_R)) startMatch(mode_);
        if (IsKeyPressed(KEY_M)) phase_ = Phase::Menu;
    }

    void updatePlaying(float dt) {
        left_ctrl_ ->update(left_,  dt);
        right_ctrl_->update(right_, dt);
        left_ .clampInside(0, SCREEN_H);
        right_.clampInside(0, SCREEN_H);

        stepBall(dt);
        handleGoals();
        checkMatchEnd();
    }

    void startMatch(Mode m) {
        mode_       = m;
        left_ctrl_  = makeController(m.left,  Side::Left,  ball_, right_);
        right_ctrl_ = makeController(m.right, Side::Right, ball_, left_);
        left_ .resetScore();
        right_.resetScore();
        centerPaddles();
        ball_.serveFromCenter((GetRandomValue(0, 1) == 0) ? -1 : +1);
        phase_      = Phase::Playing;
    }

    void centerPaddles() {
        left_ .resetTo(PADDLE_START_Y);
        right_.resetTo(PADDLE_START_Y);
    }

    // Sub-step so a fast ball can never pass through a paddle in one step.
    void stepBall(float dt) {
        const float speed    = std::hypot(ball_.vel().x, ball_.vel().y);
        const float max_step = PADDLE_W + BALL_RADIUS;
        const int   n        = std::max(1, static_cast<int>(std::ceil(speed * dt / max_step)));
        const float h        = dt / static_cast<float>(n);
        for (int i = 0; i < n; ++i) {
            ball_.step(h);
            ball_.reflectVerticalWalls(0, SCREEN_H);
            if (ball_.collidesWith(left_))  ball_.reflectOffPaddle(left_,  +1);
            if (ball_.collidesWith(right_)) ball_.reflectOffPaddle(right_, -1);
        }
    }

    void handleGoals() {
        if (ball_.pos().x + ball_.radius() < 0) {
            right_.scorePoint();
            centerPaddles();
            ball_.serveFromCenter(-1);
        } else if (ball_.pos().x - ball_.radius() > SCREEN_W) {
            left_.scorePoint();
            centerPaddles();
            ball_.serveFromCenter(+1);
        }
    }

    void checkMatchEnd() {
        const bool leftWon  = left_ .score() >= WIN_SCORE;
        const bool rightWon = right_.score() >= WIN_SCORE;
        if (!leftWon && !rightWon) return;

        end_message_ = sideLabel(leftWon ? Side::Left : Side::Right)
                     + " wins!  R = rematch   M = menu";
        phase_       = Phase::GameOver;
    }

    std::string sideLabel(Side s) const {
        const Driver mine  = (s == Side::Left) ? mode_.left.driver  : mode_.right.driver;
        const Driver other = (s == Side::Left) ? mode_.right.driver : mode_.left.driver;
        if (mine == Driver::Human) {
            if (other != Driver::Human) return "You";
            return (s == Side::Left) ? "Player 1" : "Player 2";
        }
        return std::string(driverName(mine)) + ((s == Side::Left) ? " (left)" : " (right)");
    }

    // Declaration order matters: the controllers' initializers read the members above them.
    Phase  phase_ = Phase::Menu;
    Mode   mode_  {{Driver::Human, KEY_W, KEY_S}, {Driver::BasicAI, KEY_UP, KEY_DOWN}};
    Lobby  lobby_;
    Paddle left_ {PADDLE_MARGIN,                       PADDLE_START_Y, PADDLE_W, PADDLE_H};
    Paddle right_{SCREEN_W - PADDLE_MARGIN - PADDLE_W, PADDLE_START_Y, PADDLE_W, PADDLE_H};
    Ball   ball_ {SCREEN_W / 2.0f, SCREEN_H / 2.0f, BALL_RADIUS};
    std::unique_ptr<Controller> left_ctrl_  = makeController(mode_.left,  Side::Left,  ball_, right_);
    std::unique_ptr<Controller> right_ctrl_ = makeController(mode_.right, Side::Right, ball_, left_);
    std::string end_message_;
};

// ---------------------------------------------------------------------------
// Renderer
// ---------------------------------------------------------------------------

class Renderer {
public:
    void draw(const Game& g) const {
        ClearBackground(BLACK);

        if (g.phase() == Phase::Menu) {
            drawLobby(g.mode(), g.lobby());
        } else {
            drawCourt();
            drawScores(g.left().score(), g.right().score());
            drawPaddle(g.left());
            drawPaddle(g.right());
            drawBall(g.ball());
            drawHints(g.mode());
            if (g.phase() == Phase::GameOver) drawEndOverlay(g.endMessage());
        }
        drawFps();
    }

private:
    void drawLobby(const Mode& m, const Game::Lobby& lobby) const {
        const Color muted  = {160, 165, 180, 255};
        const Color cpuTag = {140, 200, 255, 255};
        const Color accent = {255, 200,  80, 255};

        const char* title = "PONG";
        int tw = MeasureText(title, 72);
        DrawText(title, (SCREEN_W - tw) / 2, 60, 72, RAYWHITE);

        std::string hint;
        if (lobby.bind != Game::Lobby::Bind::None) {
            const char* which = (lobby.bind == Game::Lobby::Bind::Up) ? "UP" : "DOWN";
            const char* side  = (lobby.selected == Side::Left) ? "left" : "right";
            hint = std::string("Press the ") + which + " key for the " + side
                 + " paddle   |   Tab cancels";
        } else {
            hint = "Up/Down row   |   Left/Right driver   |   Tab rebind keys   |   SPACE start";
        }
        int hw = MeasureText(hint.c_str(), 18);
        DrawText(hint.c_str(), (SCREEN_W - hw) / 2, 160, 18, muted);

        const int tableLeft = 90, tableTop = 230, rowH = 48;
        const int colPaddle = tableLeft, colDriver = tableLeft + 190,
                  colUp     = tableLeft + 420, colDown = tableLeft + 540;

        DrawText("Paddle", colPaddle, tableTop, 20, muted);
        DrawText("Driver", colDriver, tableTop, 20, muted);
        DrawText("Up",     colUp,     tableTop, 20, muted);
        DrawText("Down",   colDown,   tableTop, 20, muted);

        const Side  sides[2] = {Side::Left, Side::Right};
        const Slot* slots[2] = {&m.left, &m.right};
        for (int i = 0; i < 2; ++i) {
            const Slot& s        = *slots[i];
            const bool  selected = (lobby.selected == sides[i]);
            const bool  human    = (s.driver == Driver::Human);
            const int   y        = tableTop + 34 + i * rowH;

            if (selected)
                DrawRectangle(tableLeft - 10, y - 6, 640, rowH - 6, Color{60, 60, 90, 180});

            DrawText(i == 0 ? "Left" : "Right", colPaddle, y, 24, RAYWHITE);

            std::string drv = selected ? std::string("< ") + driverName(s.driver) + " >"
                                       : driverName(s.driver);
            DrawText(drv.c_str(), colDriver, y, 24, human ? RAYWHITE : cpuTag);

            std::string up = keyToString(s.upKey), down = keyToString(s.downKey);
            Color upColor = human ? RAYWHITE : Color{90, 95, 110, 255}, downColor = upColor;
            if (selected && lobby.bind == Game::Lobby::Bind::Up)   { up   = "<press a key>"; upColor   = accent; }
            if (selected && lobby.bind == Game::Lobby::Bind::Down) { down = "<press a key>"; downColor = accent; }
            DrawText(up.c_str(),   colUp,   y, 24, upColor);
            DrawText(down.c_str(), colDown, y, 24, downColor);
        }

        std::string summary = std::string(driverName(m.left.driver)) + "  vs  "
                            + driverName(m.right.driver)
                            + "     First to " + std::to_string(WIN_SCORE) + " wins";
        int sw = MeasureText(summary.c_str(), 20);
        DrawText(summary.c_str(), (SCREEN_W - sw) / 2, SCREEN_H - 60, 20, GRAY);
    }

    void drawCourt() const {
        for (int y = 0; y < SCREEN_H; y += 24)
            DrawRectangle(SCREEN_W / 2 - 2, y, 4, 14, DARKGRAY);
    }

    void drawScores(int left, int right) const {
        DrawText(TextFormat("%d", left),  SCREEN_W / 2 - 80, 20, 48, RAYWHITE);
        DrawText(TextFormat("%d", right), SCREEN_W / 2 + 48, 20, 48, RAYWHITE);
    }

    void drawPaddle(const Paddle& p) const {
        DrawRectangleRec(p.rect(), RAYWHITE);
    }

    void drawBall(const Ball& b) const {
        DrawCircleV(b.pos(), b.radius(), RAYWHITE);
    }

    void drawHints(const Mode& m) const {
        std::string hint;
        if (m.left.driver == Driver::Human)
            hint += "Left: " + keyToString(m.left.upKey) + "/" + keyToString(m.left.downKey) + "     ";
        if (m.right.driver == Driver::Human)
            hint += "Right: " + keyToString(m.right.upKey) + "/" + keyToString(m.right.downKey);
        if (hint.empty())
            hint = std::string(driverName(m.left.driver)) + " vs "
                 + driverName(m.right.driver) + "   (demo)";
        int hw = MeasureText(hint.c_str(), 18);
        DrawText(hint.c_str(), (SCREEN_W - hw) / 2, SCREEN_H - 30, 18, DARKGRAY);
    }

    void drawFps() const {
        DrawText(TextFormat("%d FPS", GetFPS()), 10, 10, 18, DARKGRAY);
    }

    void drawEndOverlay(const std::string& msg) const {
        int tw = MeasureText(msg.c_str(), 28);
        DrawText(msg.c_str(),
                 (SCREEN_W - tw) / 2, SCREEN_H / 2 + 40, 28, YELLOW);
    }
};

int main() {
    InitWindow(SCREEN_W, SCREEN_H, "Pong");
    SetTargetFPS(60);

    Game     game;
    Renderer renderer;

    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        if (dt > 1.0f / 30.0f) dt = 1.0f / 30.0f;   // cap long hitches

        game.update(dt);

        BeginDrawing();
        renderer.draw(game);
        EndDrawing();
    }

    CloseWindow();
    return 0;
}
