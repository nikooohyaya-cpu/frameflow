#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
using namespace geode::prelude;

// dt units: 1.0 = one 60 FPS frame, 0.25 = one 240 TPS tick
constexpr float TICK = 0.25f;
constexpr float LOOKAHEAD = 20.f; // how long a ghost must survive after the input

enum class Result { Safe, Dead, Unknown };

static PlayerObject* g_ghost = nullptr;
static bool g_simulating = false, g_dead = false, g_unknown = false, g_firing = false;
struct Pending { bool active = false, down = false; float wait = 0.f; } g_pending;

static bool setting(char const* key) { return Mod::get()->getSettingValue<bool>(key); }

static Result simulate(PlayLayer* pl, bool down, float delay) {
    auto real = pl->m_player1;
    auto g = g_ghost;
    g->copyAttributes(real);
    g->m_position = real->m_position;
    g->setPosition(real->getPosition());
    g->setRotation(real->getRotation());
    g->m_yVelocity = real->m_yVelocity;
    g->m_isOnGround = real->m_isOnGround;
    g->m_isUpsideDown = real->m_isUpsideDown;
    g->m_gravityMod = real->m_gravityMod;
    g->m_playerSpeed = real->m_playerSpeed;
    g->m_jumpBuffered = real->m_jumpBuffered;
    g->m_holdingButtons = real->m_holdingButtons;

    g_simulating = true;
    g_dead = g_unknown = false;
    bool applied = false;
    for (float t = 0.f; t < delay + LOOKAHEAD && !g_dead && !g_unknown; t += TICK) {
        if (!applied && t >= delay) {
            if (down) g->pushButton(PlayerButton::Jump);
            else g->releaseButton(PlayerButton::Jump);
            applied = true;
        }
        g->m_collisionLogTop->removeAllObjects();
        g->m_collisionLogBottom->removeAllObjects();
        g->m_collisionLogLeft->removeAllObjects();
        g->m_collisionLogRight->removeAllObjects();
        g->update(TICK);
        g->updateRotation(TICK);
        pl->checkCollisions(g, TICK, false);
    }
    g_simulating = false;
    return g_dead ? Result::Dead : g_unknown ? Result::Unknown : Result::Safe;
}

class $modify(FFGame, GJBaseGameLayer) {
    void fire() {
        if (!g_pending.active) return;
        g_pending.active = false;
        g_firing = true;
        this->handleButton(g_pending.down, 1, true);
        g_firing = false;
    }

    // Vanilla and Click Between Frames inputs are both expected to arrive here
    void handleButton(bool down, int button, bool isPlayer1) {
        auto pl = PlayLayer::get();
        if (g_firing || !setting("enabled") || !pl || pl != static_cast<GJBaseGameLayer*>(this)
            || !g_ghost || button != 1 || m_gameState.m_isDualMode
            || m_levelSettings->m_platformerMode || pl->m_player1->m_isDead) {
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        }
        this->fire(); // never reorder a press and its release

        if (simulate(pl, down, 0.f) == Result::Dead) {
            float window = static_cast<float>(Mod::get()->getSettingValue<int64_t>("frames"));
            for (float d = TICK; d <= window; d += TICK) {
                if (simulate(pl, down, d) == Result::Safe) {
                    g_pending = { true, down, d };
                    return;
                }
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    int checkCollisions(PlayerObject* player, float dt, bool ignoreDamage) {
        int result = GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);
        if (!g_simulating && g_pending.active && player == m_player1) {
            g_pending.wait -= dt;
            if (g_pending.wait
