#include <navoryta/world/NavWorld.hpp>

#include <algorithm>
#include <cmath>
#include <new>
#include <string>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

const LayerSnapshot* WorldSnapshot::layer(LayerHandle h) const noexcept {
    for (const LayerSnapshot& l : m_layers) {
        if (l.handle == h) {
            return &l;
        }
    }
    return nullptr;
}

namespace {

struct LayerData {
    LayerKind kind = LayerKind::Grid;
    GridMap grid;
    std::shared_ptr<const Graph> graph;
    NodeStateArray nodeState;
};

struct Coverage {
    LayerHandle layer;
    std::vector<u32> indices; // 셀 번호 또는 노드 번호 (차단 카운트를 올린 것만)
};

struct ObstacleData {
    ObstacleDesc desc;
    std::vector<Coverage> coverage;
};

struct ChangeEntry {
    Revision revision = 0;
    std::vector<Aabb> boxes;
};

constexpr usize kMaxPendingBoxes = 256; // 넘으면 하나의 합집합 상자로 합친다

std::unexpected<Error> layerError(LayerHandle h) {
    return makeError(ErrorCode::NotFound, "navigation layer not found",
                     "layer " + std::to_string(h.index) + ":" + std::to_string(h.generation));
}

} // namespace

struct NavWorld::Impl {
    WorldDesc desc;
    SlotMap<LayerData, LayerTag> layers;
    std::vector<LayerHandle> layerOrder; // 추가 순서 (Snapshot 의 레이어 순서 — 결정적)
    SlotMap<ObstacleData, ObstacleTag> obstacles;
    std::vector<ObstacleHandle> obstacleOrder;
    bool pending = true;
    std::vector<Aabb> pendingBoxes;
    std::deque<ChangeEntry> history;
    Revision revision = 0;
    u64 publishCount = 0;
    std::shared_ptr<const WorldSnapshot> snapshot;

    void markDirty(const Aabb& box) {
        pending = true;
        if (box.empty()) {
            return;
        }
        if (pendingBoxes.size() >= kMaxPendingBoxes) {
            Aabb u = pendingBoxes.front();
            for (const Aabb& b : pendingBoxes) {
                u.expand(b);
            }
            u.expand(box);
            pendingBoxes.assign(1, u);
            return;
        }
        pendingBoxes.push_back(box);
    }

    // 장애물 하나를 레이어 하나에 적용하고 적용 목록을 돌려준다
    Coverage apply(const ObstacleDesc& d, LayerHandle lh, LayerData& layer) {
        Coverage cov{lh, {}};
        if (((d.layerMask >> (lh.index & 63u)) & 1u) == 0) {
            return cov;
        }
        const UpAxis up = desc.up;
        if (layer.kind == LayerKind::Grid) {
            GridMap& g = layer.grid;
            const Aabb b = obstacleBounds(d, up);
            Vec2 lo = toPlane(b.min, up);
            Vec2 hi = toPlane(b.max, up);
            const Vec2 o = toPlane(g.origin(), up);
            const f32 inv = 1.f / g.cellSize();
            auto cellRange = [&](f32 v0, f32 v1, f32 org, u32 count, i32& a, i32& c) {
                const f32 fa = std::floor((v0 - org) * inv);
                const f32 fc = std::floor((v1 - org) * inv);
                a = fa < 0.f ? 0 : (fa > static_cast<f32>(count - 1) ? static_cast<i32>(count) : static_cast<i32>(fa));
                c = fc < 0.f ? -1 : (fc > static_cast<f32>(count - 1) ? static_cast<i32>(count - 1) : static_cast<i32>(fc));
            };
            i32 x0, x1, y0, y1;
            cellRange(lo.x, hi.x, o.x, g.width(), x0, x1);
            cellRange(lo.y, hi.y, o.y, g.height(), y0, y1);
            const f32 h = g.planeHeight();
            const f32 cs = g.cellSize();
            for (i32 y = y0; y <= y1; ++y) {
                for (i32 x = x0; x <= x1; ++x) {
                    const Vec2 clo{o.x + static_cast<f32>(x) * cs, o.y + static_cast<f32>(y) * cs};
                    const Vec2 chi{clo.x + cs, clo.y + cs};
                    if (obstacleOverlapsCell(d, up, h, clo, chi) && g.addBlock(x, y)) {
                        cov.indices.push_back(g.nodeOf(x, y));
                    }
                }
            }
            (void)lo;
            (void)hi;
        } else if (layer.graph) {
            const Graph& gr = *layer.graph;
            const Aabb b = obstacleBounds(d, up);
            gr.pointIndex().forEachInAabb(b, [&](u32 n) {
                if (!obstacleContainsPoint(d, up, gr.position(n))) {
                    return;
                }
                u16& s = layer.nodeState.mut(n);
                if ((s & 0x7FFF) == 0x7FFF) {
                    return; // 포화 — 기록하지 않는다 (제거도 하지 않게)
                }
                ++s;
                cov.indices.push_back(n);
            });
            std::sort(cov.indices.begin(), cov.indices.end()); // forEachInAabb 순서는 셀 순서 — 정렬해 둔다
        }
        return cov;
    }

    void unapply(const Coverage& cov) {
        LayerData* layer = layers.get(cov.layer);
        if (layer == nullptr) {
            return; // 레이어가 이미 지워졌다
        }
        if (layer->kind == LayerKind::Grid) {
            for (u32 idx : cov.indices) {
                const CellCoord c = layer->grid.coordOf(idx);
                layer->grid.removeBlock(c.x, c.y);
            }
        } else {
            for (u32 n : cov.indices) {
                u16& s = layer->nodeState.mut(n);
                if ((s & 0x7FFF) != 0) {
                    --s;
                }
            }
        }
    }

    void applyAll(ObstacleData& o) {
        o.coverage.clear();
        for (LayerHandle lh : layerOrder) {
            LayerData* l = layers.get(lh);
            Coverage c = apply(o.desc, lh, *l);
            if (!c.indices.empty()) {
                o.coverage.push_back(std::move(c));
            }
        }
    }
    void unapplyAll(ObstacleData& o) {
        for (const Coverage& c : o.coverage) {
            unapply(c);
        }
        o.coverage.clear();
    }

    LayerData* gridLayer(LayerHandle h) {
        LayerData* l = layers.get(h);
        return l != nullptr && l->kind == LayerKind::Grid ? l : nullptr;
    }
};

NavWorld::NavWorld(const WorldDesc& desc) : m(std::make_unique<Impl>()) {
    m->desc = desc;
    m->desc.changeHistory = std::max<u32>(desc.changeHistory, 1);
}
NavWorld::NavWorld(NavWorld&&) noexcept = default;
NavWorld& NavWorld::operator=(NavWorld&&) noexcept = default;
NavWorld::~NavWorld() = default;

UpAxis NavWorld::up() const noexcept {
    return m->desc.up;
}

Result<LayerHandle> NavWorld::addGridLayer(const GridDesc& desc) {
    GridDesc d = desc;
    d.up = m->desc.up;
    auto grid = GridMap::create(d);
    if (!grid) {
        return std::unexpected(grid.error());
    }
    LayerData data;
    data.kind = LayerKind::Grid;
    data.grid = std::move(*grid);
    const LayerHandle h = m->layers.emplace(std::move(data));
    if (!h.valid()) {
        return makeError(ErrorCode::OutOfRange, "too many layers");
    }
    m->layerOrder.push_back(h);
    LayerData& l = *m->layers.get(h);
    for (ObstacleHandle oh : m->obstacleOrder) { // 기존 장애물을 새 레이어에 적용
        ObstacleData& o = *m->obstacles.get(oh);
        Coverage c = m->apply(o.desc, h, l);
        if (!c.indices.empty()) {
            o.coverage.push_back(std::move(c));
        }
    }
    m->markDirty(l.grid.bounds());
    return h;
}

Result<LayerHandle> NavWorld::addGraphLayer(std::shared_ptr<const Graph> graph) {
    if (!graph) {
        return makeError(ErrorCode::InvalidArgument, "graph is null");
    }
    LayerData data;
    data.kind = LayerKind::Graph;
    try {
        data.nodeState.resize(graph->nodeCount(), 0);
    } catch (const std::bad_alloc&) {
        return makeError(ErrorCode::OutOfMemory, "graph layer: out of memory");
    }
    data.graph = std::move(graph);
    const LayerHandle h = m->layers.emplace(std::move(data));
    if (!h.valid()) {
        return makeError(ErrorCode::OutOfRange, "too many layers");
    }
    m->layerOrder.push_back(h);
    LayerData& l = *m->layers.get(h);
    for (ObstacleHandle oh : m->obstacleOrder) {
        ObstacleData& o = *m->obstacles.get(oh);
        Coverage c = m->apply(o.desc, h, l);
        if (!c.indices.empty()) {
            o.coverage.push_back(std::move(c));
        }
    }
    m->markDirty(l.graph->bounds());
    return h;
}

Result<void> NavWorld::removeLayer(LayerHandle layer) {
    const LayerData* l = m->layers.get(layer);
    if (l == nullptr) {
        return layerError(layer);
    }
    const Aabb b = l->kind == LayerKind::Grid ? l->grid.bounds() : l->graph->bounds();
    m->layers.remove(layer);
    std::erase(m->layerOrder, layer);
    for (ObstacleHandle oh : m->obstacleOrder) {
        std::erase_if(m->obstacles.get(oh)->coverage, [&](const Coverage& c) { return c.layer == layer; });
    }
    m->markDirty(b);
    return {};
}

bool NavWorld::hasLayer(LayerHandle layer) const noexcept {
    return m->layers.contains(layer);
}

Result<LayerKind> NavWorld::layerKind(LayerHandle layer) const {
    const LayerData* l = m->layers.get(layer);
    if (l == nullptr) {
        return layerError(layer);
    }
    return l->kind;
}

usize NavWorld::layerCount() const noexcept {
    return m->layers.size();
}

const GridMap* NavWorld::grid(LayerHandle layer) const noexcept {
    const LayerData* l = m->layers.get(layer);
    return l != nullptr && l->kind == LayerKind::Grid ? &l->grid : nullptr;
}

const Graph* NavWorld::graph(LayerHandle layer) const noexcept {
    const LayerData* l = m->layers.get(layer);
    return l != nullptr && l->kind == LayerKind::Graph ? l->graph.get() : nullptr;
}

Result<void> NavWorld::setCell(LayerHandle layer, i32 x, i32 y, u8 cost, AreaId area) {
    LayerData* l = m->gridLayer(layer);
    if (l == nullptr) {
        return layerError(layer);
    }
    if (!l->grid.inBounds(x, y)) {
        return makeError(ErrorCode::OutOfRange, "cell out of bounds", std::to_string(x) + "," + std::to_string(y));
    }
    if (area >= kMaxAreas) {
        return makeError(ErrorCode::InvalidArgument, "area must be < 64");
    }
    if (l->grid.cost(x, y) == cost && l->grid.area(x, y) == area) {
        return {};
    }
    l->grid.setCell(x, y, cost, area);
    m->markDirty(l->grid.cellBounds(x, y));
    return {};
}

Result<void> NavWorld::setCellCost(LayerHandle layer, i32 x, i32 y, u8 cost) {
    LayerData* l = m->gridLayer(layer);
    if (l == nullptr) {
        return layerError(layer);
    }
    return setCell(layer, x, y, cost, l->grid.area(x, y));
}

Result<u32> NavWorld::fillRect(LayerHandle layer, i32 x0, i32 y0, i32 w, i32 h, u8 cost, AreaId area) {
    LayerData* l = m->gridLayer(layer);
    if (l == nullptr) {
        return layerError(layer);
    }
    if (area >= kMaxAreas) {
        return makeError(ErrorCode::InvalidArgument, "area must be < 64");
    }
    const u32 changed = l->grid.fillRect(x0, y0, w, h, cost, area);
    if (changed > 0) {
        const i32 xa = std::max(x0, 0);
        const i32 ya = std::max(y0, 0);
        const i32 xb = static_cast<i32>(std::min<i64>(static_cast<i64>(x0) + w, l->grid.width()) - 1);
        const i32 yb = static_cast<i32>(std::min<i64>(static_cast<i64>(y0) + h, l->grid.height()) - 1);
        Aabb b = l->grid.cellBounds(xa, ya);
        b.expand(l->grid.cellBounds(xb, yb));
        m->markDirty(b);
    }
    return changed;
}

Result<void> NavWorld::setNodeEnabled(LayerHandle layer, NodeId node, bool enabled) {
    LayerData* l = m->layers.get(layer);
    if (l == nullptr || l->kind != LayerKind::Graph) {
        return layerError(layer);
    }
    if (node >= l->graph->nodeCount()) {
        return makeError(ErrorCode::OutOfRange, "node out of range", std::to_string(node));
    }
    const u16 cur = l->nodeState[node];
    const u16 next = enabled ? static_cast<u16>(cur & ~kNodeDisabledBit) : static_cast<u16>(cur | kNodeDisabledBit);
    if (cur != next) {
        l->nodeState.set(node, next);
        const Vec3 p = l->graph->position(node);
        m->markDirty(Aabb::fromMinMax(p, p));
    }
    return {};
}

Result<ObstacleHandle> NavWorld::addObstacle(const ObstacleDesc& desc) {
    if (!obstacleValid(desc)) {
        return makeError(ErrorCode::InvalidArgument, "invalid obstacle (non-finite position or non-positive size)");
    }
    try {
        const ObstacleHandle h = m->obstacles.emplace(ObstacleData{desc, {}});
        if (!h.valid()) {
            return makeError(ErrorCode::OutOfRange, "too many obstacles");
        }
        m->obstacleOrder.push_back(h);
        m->applyAll(*m->obstacles.get(h));
        m->markDirty(obstacleBounds(desc, m->desc.up));
        return h;
    } catch (const std::bad_alloc&) {
        return makeError(ErrorCode::OutOfMemory, "addObstacle: out of memory");
    }
}

Result<void> NavWorld::updateObstacle(ObstacleHandle h, const ObstacleDesc& desc) {
    ObstacleData* o = m->obstacles.get(h);
    if (o == nullptr) {
        return makeError(ErrorCode::NotFound, "obstacle not found");
    }
    if (!obstacleValid(desc)) {
        return makeError(ErrorCode::InvalidArgument, "invalid obstacle (non-finite position or non-positive size)");
    }
    const Aabb before = obstacleBounds(o->desc, m->desc.up);
    m->unapplyAll(*o);
    o->desc = desc;
    m->applyAll(*o);
    m->markDirty(before);
    m->markDirty(obstacleBounds(desc, m->desc.up));
    return {};
}

Result<void> NavWorld::moveObstacle(ObstacleHandle h, Vec3 center) {
    const ObstacleData* o = m->obstacles.get(h);
    if (o == nullptr) {
        return makeError(ErrorCode::NotFound, "obstacle not found");
    }
    ObstacleDesc d = o->desc;
    d.center = center;
    return updateObstacle(h, d);
}

Result<void> NavWorld::removeObstacle(ObstacleHandle h) {
    ObstacleData* o = m->obstacles.get(h);
    if (o == nullptr) {
        return makeError(ErrorCode::NotFound, "obstacle not found");
    }
    m->unapplyAll(*o);
    m->markDirty(obstacleBounds(o->desc, m->desc.up));
    m->obstacles.remove(h);
    std::erase(m->obstacleOrder, h);
    return {};
}

const ObstacleDesc* NavWorld::obstacle(ObstacleHandle h) const noexcept {
    const ObstacleData* o = m->obstacles.get(h);
    return o != nullptr ? &o->desc : nullptr;
}

usize NavWorld::obstacleCount() const noexcept {
    return m->obstacles.size();
}

usize NavWorld::obstacleCoverage(ObstacleHandle h) const noexcept {
    const ObstacleData* o = m->obstacles.get(h);
    usize n = 0;
    if (o != nullptr) {
        for (const Coverage& c : o->coverage) {
            n += c.indices.size();
        }
    }
    return n;
}

bool NavWorld::hasPendingChanges() const noexcept {
    return m->pending;
}

Revision NavWorld::revision() const noexcept {
    return m->revision;
}

std::shared_ptr<const WorldSnapshot> NavWorld::snapshot() {
    if (!m->pending && m->snapshot) {
        return m->snapshot;
    }
    auto s = std::make_shared<WorldSnapshot>();
    s->m_revision = ++m->revision;
    s->m_up = m->desc.up;
    s->m_layers.reserve(m->layerOrder.size());
    for (LayerHandle lh : m->layerOrder) {
        const LayerData& l = *m->layers.get(lh);
        LayerSnapshot ls;
        ls.handle = lh;
        ls.kind = l.kind;
        if (l.kind == LayerKind::Grid) {
            ls.grid = l.grid; // 청크 포인터만 복사
        } else {
            ls.graph = l.graph;
            ls.nodeState = l.nodeState;
        }
        s->m_layers.push_back(std::move(ls));
    }
    s->m_obstacles.reserve(m->obstacleOrder.size());
    for (ObstacleHandle oh : m->obstacleOrder) {
        s->m_obstacles.push_back(ObstacleSnapshot{oh, m->obstacles.get(oh)->desc});
    }
    m->history.push_back(ChangeEntry{m->revision, std::move(m->pendingBoxes)});
    m->pendingBoxes.clear();
    while (m->history.size() > m->desc.changeHistory) {
        m->history.pop_front();
    }
    m->pending = false;
    ++m->publishCount;
    m->snapshot = std::move(s);
    return m->snapshot;
}

bool NavWorld::changesSince(Revision since, std::vector<Aabb>& out) const {
    if (since >= m->revision) {
        return true;
    }
    if (m->history.empty() || m->history.front().revision > since + 1) {
        return false;
    }
    for (const ChangeEntry& e : m->history) {
        if (e.revision > since) {
            out.insert(out.end(), e.boxes.begin(), e.boxes.end());
        }
    }
    return true;
}

WorldStats NavWorld::stats() const noexcept {
    WorldStats s;
    s.revision = m->revision;
    s.layerCount = static_cast<u32>(m->layers.size());
    s.obstacleCount = static_cast<u32>(m->obstacles.size());
    s.publishCount = m->publishCount;
    for (const LayerData& l : m->layers.values()) {
        if (l.kind == LayerKind::Grid) {
            s.gridCellCount += l.grid.cellCount();
            s.memoryBytes += l.grid.memoryBytes();
        } else if (l.graph) {
            s.graphNodeCount += l.graph->nodeCount();
            s.graphEdgeCount += l.graph->edgeCount();
            s.memoryBytes += l.graph->memoryBytes() + l.nodeState.chunkCount() * 4096u * sizeof(u16);
        }
    }
    return s;
}

} // namespace navoryta
