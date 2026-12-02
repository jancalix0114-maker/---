#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <cmath>
#include <cstdint>
#include <climits>
#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <vector>

using namespace geode::prelude;

enum class Style { Limbo, Exasperation };

struct Cell {
    int id = 0;
    bool solid = false;
    bool slope = false;
    GameObject* obj = nullptr;
};

using Grid = std::map<std::pair<int, int>, Cell>;

static std::vector<Ref<GameObject>> g_placed;  // everything we generated (for Undo)
static std::vector<Ref<GameObject>> g_source;  // last selection (for Regenerate)
static Style g_style = Style::Limbo;
static uint32_t g_seed = 1;

static uint32_t hsh(int x, int y, uint32_t s) {
    uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ s * 83492791u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return h;
}

static std::vector<int> parseIds(std::string const& s) {
    std::vector<int> out;
    std::stringstream ss(s);
    std::string t;
    while (std::getline(ss, t, ',')) {
        try {
            out.push_back(std::stoi(t));
        } catch (...) {}
    }
    return out;
}

// Decoration object. Always "no touch" so original hitboxes are untouched.
static GameObject* deco(LevelEditorLayer* l, int id, float x, float y, float sx, float sy,
                        float rot, ZLayer zl, int zo, int channel) {
    auto o = l->createObject(id, ccp(x, y), true); // noUndo: we track objects ourselves
    if (!o) return nullptr;

    o->setScaleX(sx);
    o->setScaleY(sy);
    o->setRotation(rot);
    o->m_zLayer = zl;
    o->m_zOrder = zo;
    o->m_isNoTouch = true;

    if (o->m_baseColor) {
        o->m_baseColor->m_colorID = channel;
    }

    g_placed.push_back(o);
    return o;
}

static void clearGenerated(LevelEditorLayer* l) {
    for (auto& o : g_placed) {
        if (o) l->removeObject(o, true);
    }
    g_placed.clear();
}

static void generate(LevelEditorLayer* l) {
    if (g_source.empty()) return;

    auto mod = Mod::get();
    int density = (int)mod->getSettingValue<int64_t>("density");
    int colMain = (int)mod->getSettingValue<int64_t>("color-main");
    int acc = (int)mod->getSettingValue<int64_t>("color-accent");
    bool limbo = g_style == Style::Limbo;

    // Build occupancy grid from the selection. Hazards are never decorated over.
    Grid grid;
    std::set<int> srcIds;
    int minx = INT_MAX, maxx = INT_MIN, miny = INT_MAX, maxy = INT_MIN;

    for (auto& o : g_source) {
        if (!o) continue;
        if (o->m_objectType == GameObjectType::Hazard) continue;

        bool solid = o->m_objectType == GameObjectType::Solid;
        bool slope = o->m_objectType == GameObjectType::Slope;
        if (!solid && !slope) continue;

        int cx = (int)std::floor(o->getPositionX() / 30.f);
        int cy = (int)std::floor(o->getPositionY() / 30.f);

        grid[{cx, cy}] = Cell{o->m_objectID, solid, slope, o};
        srcIds.insert(o->m_objectID);

        minx = std::min(minx, cx);
        maxx = std::max(maxx, cx);
        miny = std::min(miny, cy);
        maxy = std::max(maxy, cy);
    }

    if (grid.empty()) return;

    // Palette: user-set IDs, else fall back to the structure's own block IDs
    auto pal = parseIds(mod->getSettingValue<std::string>(limbo ? "palette-limbo" : "palette-exasp"));
    if (pal.empty()) {
        pal.assign(srcIds.begin(), srcIds.end());
    }
    if (pal.empty()) return; // nothing to place

    std::map<std::pair<int, int>, int> pick; // anti-repetition memory

    auto choose = [&](int cx, int cy, int salt) {
        int n = (int)pal.size();
        int i = (int)(hsh(cx, cy, g_seed + salt) % n);
        if (n > 1) {
            auto L = pick.find({cx - 1, cy});
            auto D = pick.find({cx, cy - 1});
            if ((L != pick.end() && L->second == i) || (D != pick.end() && D->second == i)) {
                i = (i + 1) % n;
            }
        }
        pick[{cx, cy}] = i;
        return pal[i];
    };

    auto filled = [&](int x, int y) {
        auto it = grid.find({x, y});
        return it != grid.end() && it->second.solid;
    };

    auto roll = [&](int cx, int cy, int salt) {
        return (int)(hsh(cx, cy, g_seed * 7 + salt) % 100) < density;
    };

    // 1) Atmospheric background: dim layered panels behind the structure
    for (int cy = miny - 1; cy <= maxy + 1; cy++) {
        for (int cx = minx - 1; cx <= maxx + 1; cx++) {
            if (grid.count({cx, cy}) || !roll(cx, cy, 11)) continue;

            bool nearSolid = filled(cx - 1, cy) || filled(cx + 1, cy) ||
                             filled(cx, cy - 1) || filled(cx, cy + 1);
            if (!nearSolid) continue;

            float s = limbo ? 0.9f : 0.6f + (hsh(cx, cy, g_seed) % 40) / 100.f;
            deco(l, choose(cx, cy, 1), cx * 30.f + 15.f, cy * 30.f + 15.f,
                 s, s, 0.f, ZLayer::B4, -5, colMain);
        }
    }

    for (auto& [pos, c] : grid) {
        auto [cx, cy] = pos;
        float px = cx * 30.f + 15.f;
        float py = cy * 30.f + 15.f;

        bool up = filled(cx, cy + 1);
        bool dn = filled(cx, cy - 1);
        bool lf = filled(cx - 1, cy);
        bool rt = filled(cx + 1, cy);

        if (c.slope) {
            // trim along the diagonal, matching rotation/flip
            float rot = c.obj->getRotation() + 45.f +
                        (c.obj->isFlipX() != c.obj->isFlipY() ? 90.f : 0.f);
            deco(l, choose(cx, cy, 2), px, py, 1.41f, 0.18f, rot, ZLayer::T1, 5, acc);
            continue;
        }

        // 2) Outline: dark trim on every exposed side
        float t = limbo ? 0.12f : 0.2f;
        if (!up) deco(l, choose(cx, cy, 3), px, py + 13.f, 1.f, t, 0.f, ZLayer::T1, 4, acc);
        if (!dn) deco(l, choose(cx, cy, 4), px, py - 13.f, 1.f, t, 0.f, ZLayer::T1, 4, acc);
        if (!lf) deco(l, choose(cx, cy, 5), px - 13.f, py, t, 1.f, 0.f, ZLayer::T1, 4, acc);
        if (!rt) deco(l, choose(cx, cy, 6), px + 13.f, py, t, 1.f, 0.f, ZLayer::T1, 4, acc);

        // 3) Inner design
        int dx = std::min(cx - minx, maxx - cx); // distance from edge for symmetry

        if (roll(cx, cy, 20)) {
            // inset panel
            deco(l, choose(cx, cy, 7), px, py, 0.8f, 0.8f, 0.f, ZLayer::B1, 2, colMain);
        }

        if (limbo) {
            if (roll(dx, cy, 30)) { // symmetric motif
                int k = (int)(hsh(dx, cy, g_seed) % 3);
                if (k == 0) {
                    // diamond
                    deco(l, choose(cx, cy, 8), px, py, 0.4f, 0.4f, 45.f, ZLayer::T1, 6, acc);
                } else if (k == 1) {
                    // cross
                    deco(l, choose(cx, cy, 9), px, py, 0.6f, 0.1f, 0.f, ZLayer::T1, 6, acc);
                    deco(l, choose(cx, cy, 10), px, py, 0.1f, 0.6f, 0.f, ZLayer::T1, 6, acc);
                } else {
                    // dot
                    deco(l, choose(cx, cy, 12), px, py, 0.25f, 0.25f, 0.f, ZLayer::T1, 6, acc);
                }
            }
        } else {
            // Exasperation style
            if (roll(cx, cy, 31)) {
                // diagonal bracing
                float r = (hsh(cx, cy, g_seed) & 1) ? 45.f : -45.f;
                deco(l, choose(cx, cy, 13), px, py, 1.3f, 0.12f, r, ZLayer::T1, 6, acc);
            }
            if (roll(cx, cy, 32)) {
                // corner rivets
                for (int sx : {-1, 1}) {
                    for (int sy : {-1, 1}) {
                        deco(l, choose(cx, cy, 14), px + sx * 10.f, py + sy * 10.f,
                             0.12f, 0.12f, 0.f, ZLayer::T2, 8, acc);
                    }
                }
            }
            if (!up && roll(cx, cy, 33)) {
                // sharp sawtooth along exposed tops
                float jag = 0.2f + (hsh(cx, cy, g_seed + 5) % 30) / 100.f;
                deco(l, choose(cx, cy, 15), px, py + 16.f, 0.35f, jag, 45.f, ZLayer::T1, 7, colMain);
            }
        }
    }
}

class $modify(AADUI, EditorUI) {
    bool init(LevelEditorLayer* lel) {
        if (!EditorUI::init(lel)) return false;

        auto menu = CCMenu::create();
        menu->setPosition({55.f, CCDirector::get()->getWinSize().height / 2});
        menu->setLayout(ColumnLayout::create()->setAxisReverse(true)->setGap(4.f));
        menu->setID("auto-deco-menu"_spr);

        auto add = [&](char const* label, int act) {
            auto spr = ButtonSprite::create(label, "bigFont.fnt", "GJ_button_04.png", 0.55f);
            auto btn = CCMenuItemExt::createSpriteExtra(spr, [this, act](CCMenuItemSpriteExtra*) {
                this->run(act);
            });
            menu->addChild(btn);
        };

        add("Limbo", 0);
        add("Exasp.", 1);
        add("Regen", 2);
        add("Undo", 3);

        menu->updateLayout();
        this->addChild(menu, 100);

        return true;
    }

    void run(int act) {
        auto l = m_editorLayer;
        if (!l) return;

        if (act == 3) { // Undo
            clearGenerated(l);
            return;
        }

        if (act == 2) { // Regen
            clearGenerated(l);
            g_seed++;
            generate(l);
            return;
        }

        // Limbo (0) or Exasperation (1)
        auto sel = this->getSelectedObjects();
        if (!sel || sel->count() == 0) {
            FLAlertLayer::create("Auto Deco", "Select a block structure first.", "OK")->show();
            return;
        }

        clearGenerated(l);
        g_source.clear();

        for (auto o : CCArrayExt<GameObject*>(sel)) {
            g_source.push_back(o);
        }

        g_style = (act == 0) ? Style::Limbo : Style::Exasperation;
        g_seed++;
        generate(l);
    }
};
