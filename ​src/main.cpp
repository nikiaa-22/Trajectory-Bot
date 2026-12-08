#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace {
    constexpr float HALF = 15.f;                 // cube half-size
    constexpr float JUMP_V = 11.180032f;         // cube jump velocity (units/frame @60)
    constexpr float GRAV = 0.958199f;            // gravity (units/frame^2)
    constexpr float MAX_FALL = 15.f;
    constexpr float FLOOR_TOP = 90.f;
    constexpr float COL = 30.f;
    constexpr float SPEED_1X = 311.58f / 60.f;   // units/frame at 1x

    struct Box { float x1, y1, x2, y2; bool hazard; };
    struct S { float x, y, vy, speed; bool ground; };

    std::vector<Box> g_boxes;
    std::unordered_map<int, std::vector<int>> g_grid;
    std::unordered_set<int> g_badJump;           // learned: jump buckets that led to death
    std::vector<CCPoint> g_deaths;               // learned: failed X points

    template <class F>
    bool query(float x1, float y1, float x2, float y2, F f) {
        int c1 = (int)std::floor(x1 / COL), c2 = (int)std::floor(x2 / COL);
        for (int c = c1; c <= c2; ++c) {
            auto it = g_grid.find(c);
            if (it == g_grid.end()) continue;
            for (int i : it->second) {
                const Box& b = g_boxes[i];
                if (b.x2 <= x1 || b.x1 >= x2 || b.y2 <= y1 || b.y1 >= y2) continue;
                if (f(b)) return true;
            }
        }
        return false;
    }

    bool hazardAhead(const S& s) {
        return query(s.x, 0.f, s.x + 150.f, 4000.f, [](const Box& b) { return b.hazard; });
    }

    // Advance one frame. Returns false if the cube dies.
    bool stepSim(S& s, bool jump) {
        if (jump && s.ground) { s.vy = JUMP_V; s.ground = false; }
        float prevBottom = s.y - HALF;
        if (!s.ground) {
            s.vy -= GRAV;
            if (s.vy < -MAX_FALL) s.vy = -MAX_FALL;
        } else s.vy = 0.f;
        s.x += s.speed;
        s.y += s.vy;

        bool landed = false;
        if (s.y - HALF <= FLOOR_TOP) { s.y = FLOOR_TOP + HALF; s.vy = 0.f; landed = true; }

        bool dead = false;
        query(s.x - HALF, s.y - HALF, s.x + HALF, s.y + HALF, [&](const Box& b) {
            if (b.hazard) { dead = true; return true; }
            if (s.vy <= 0.f && prevBottom >= b.y2 - 10.f) {
                s.y = b.y2 + HALF; s.vy = 0.f; landed = true; return false;
            }
            dead = true; return true;
        });
        if (dead) return false;

        if (!landed && s.vy <= 0.f) {
            query(s.x - HALF + 1.f, s.y - HALF - 1.5f, s.x + HALF - 1.f, s.y - HALF + 0.5f,
                [&](const Box& b) {
                    if (!b.hazard && std::fabs(b.y2 - (s.y - HALF)) < 2.f) { landed = true; return true; }
                    return false;
                });
        }
        s.ground = landed;
        return true;
    }

    // Frames survived with no input, allowing up to `left` future jumps (best case).
    int survive(S s, int left, int H) {
        int best = 0;
        for (int f = 0; f < H; ++f) {
            if (left > 0 && s.ground && (f % 2 == 0) && hazardAhead(s)) {
                S j = s;
                if (stepSim(j, true)) {
                    best = std::max(best, f + 1 + survive(j, left - 1, H - f - 1));
                    if (best >= H) return H;
                }
            }
            if (!stepSim(s, false)) return std::max(best, f);
        }
        return H;
    }

    int branchScore(S s, bool jump, int H) {
        if (!stepSim(s, jump)) return 0;
        return 1 + survive(s, 1, H - 1);
    }

    // Straight-line projection for drawing. Returns true if it dies (X at last point).
    bool simPath(S s, bool jumpFirst, int H, std::vector<CCPoint>& pts) {
        pts.push_back({s.x, s.y});
        for (int f = 0; f < H; ++f) {
            if (!stepSim(s, f == 0 && jumpFirst)) return true;
            pts.push_back({s.x, s.y});
        }
        return false;
    }

    void buildGrid(PlayLayer* pl) {
        g_boxes.clear();
        g_grid.clear();
        if (!pl->m_objects) return;
        for (auto obj : CCArrayExt<GameObject*>(pl->m_objects)) {
            bool haz = obj->m_objectType == GameObjectType::Hazard;
            bool sol = obj->m_objectType == GameObjectType::Solid || obj->m_objectType == GameObjectType::Slope;
            if (!haz && !sol) continue;
            if (obj->m_isNoTouch) continue;
            CCRect r = obj->getObjectRect();
            int idx = (int)g_boxes.size();
            g_boxes.push_back({r.getMinX(), r.getMinY(), r.getMaxX(), r.getMaxY(), haz});
            int c1 = (int)std::floor(r.getMinX() / COL);
            int c2 = std::min(c1 + 400, (int)std::floor(r.getMaxX() / COL));
            for (int c = c1; c <= c2; ++c) g_grid[c].push_back(idx);
        }
    }

    void drawX(CCDrawNode* d, CCPoint p, ccColor4F col) {
        d->drawSegment({p.x - 6, p.y - 6}, {p.x + 6, p.y + 6}, 1.5f, col);
        d->drawSegment({p.x - 6, p.y + 6}, {p.x + 6, p.y - 6}, 1.5f, col);
    }
}

class $modify(TBLayer, PlayLayer) {
    struct Fields {
        CCDrawNode* draw = nullptr;
        bool pressed = false;
        float lastJumpX = -1e9f;
    };

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        buildGrid(this);
        auto d = CCDrawNode::create();
        m_objectLayer->addChild(d, 9999);
        m_fields->draw = d;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->pressed = false;
        m_fields->lastJumpX = -1e9f;
    }

    void onQuit() {
        g_badJump.clear();
        g_deaths.clear();
        g_boxes.clear();
        g_grid.clear();
        PlayLayer::onQuit();
    }

    void destroyPlayer(PlayerObject* p, GameObject* o) {
        if (p == m_player1 && Mod::get()->getSettingValue<bool>("enabled")) {
            g_deaths.push_back(p->getPosition());
            if (g_deaths.size() > 60) g_deaths.erase(g_deaths.begin());
            float jx = m_fields->lastJumpX;
            if (p->getPositionX() - jx < 500.f) {
                int b = (int)(jx / 6.f);
                g_badJump.insert(b - 1);
                g_badJump.insert(b);
                g_badJump.insert(b + 1);
            }
        }
        PlayLayer::destroyPlayer(p, o);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        auto f = m_fields.self();
        auto mod = Mod::get();
        auto p = m_player1;
        if (f->draw) f->draw->clear();
        if (!mod->getSettingValue<bool>("enabled") || !p || p->m_isDead) return;

        bool cube = !(p->m_isShip || p->m_isBird || p->m_isBall || p->m_isDart ||
                      p->m_isRobot || p->m_isSpider || p->m_isSwing);
        if (!cube || p->m_isUpsideDown) return;

        if (f->pressed) {
            this->handleButton(false, 1, true);
            f->pressed = false;
        }

        int H = (int)mod->getSettingValue<int64_t>("horizon");
        S s{p->getPositionX(), p->getPositionY(), (float)p->m_yVelocity,
            SPEED_1X * p->m_playerSpeed, p->m_isOnGround};

        if (s.ground) {
            int a = branchScore(s, true, H);
            int b = branchScore(s, false, H);
            int margin = g_badJump.count((int)(s.x / 6.f)) ? 8 : 0;
            if (a > b + margin) {
                this->handleButton(true, 1, true);
                f->pressed = true;
                f->lastJumpX = s.x;
            }
        }

        if (f->draw && mod->getSettingValue<bool>("show-paths")) {
            std::vector<CCPoint> noJump, jump;
            bool dn = simPath(s, false, H, noJump);
            bool dj = simPath(s, true, H, jump);
            for (size_t i = 1; i < noJump.size(); ++i)
                f->draw->drawSegment(noJump[i - 1], noJump[i], 1.f, {0.3f, 0.6f, 1.f, 1.f});
            for (size_t i = 1; i < jump.size(); ++i)
                f->draw->drawSegment(jump[i - 1], jump[i], 1.f, {1.f, 0.9f, 0.2f, 1.f});
            if (dn) drawX(f->draw, noJump.back(), {1.f, 0.f, 0.f, 1.f});
            if (dj) drawX(f->draw, jump.back(), {1.f, 0.f, 0.f, 1.f});
            for (auto& d : g_deaths) drawX(f->draw, d, {1.f, 0.4f, 0.f, 0.8f});
        }
    }
};
