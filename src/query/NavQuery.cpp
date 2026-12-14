#include <navoryta/query/NavQuery.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <new>
#include <string>

#include <axiontela/random/CounterRng.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

void PathResult::clear() noexcept {
    status = PathStatus::Failed;
    reason = FailureReason::None;
    points.clear();
    nodes.clear();
    nodePointOffset = 0;
    smoothed = false;
    cost = 0.f;
    distance = 0.f;
    nodesExpanded = 0;
    computeMilliseconds = 0.0;
    revision = 0;
    layer = {};
}

namespace {

std::unexpected<Error> noLayer() {
    return makeError(ErrorCode::NotFound, "navigation layer not found in snapshot");
}

bool gridPassable(const GridMap& g, NodeId n, const QueryFilter& f) noexcept {
    const CellCoord c = g.coordOf(n);
    return g.passable(c.x, c.y, f);
}

Vec3 projectToGrid(const GridMap& g, Vec3 p) noexcept {
    return fromPlane(toPlane(p, g.up()), g.planeHeight(), g.up());
}

// p 에서 가장 가까운 통행 셀 (셀 중심 거리 기준, 같으면 작은 번호). maxDistance ≤ 0 이면 제한 없음.
NodeId nearestWalkableCell(const GridMap& g, Vec3 p, f32 maxDistance, const QueryFilter& f) noexcept {
    if (!isFinite(p)) {
        return kInvalidNode;
    }
    const CellCoord raw = g.cellOf(p);
    const i32 w = static_cast<i32>(g.width());
    const i32 h = static_cast<i32>(g.height());
    const i32 cx = std::clamp(raw.x, -1, w);
    const i32 cy = std::clamp(raw.y, -1, h);
    const Vec2 q = toPlane(p, g.up());
    const Vec2 o = toPlane(g.origin(), g.up());
    const f32 cs = g.cellSize();
    const bool limited = maxDistance > 0.f;
    f32 best2 = limited ? maxDistance * maxDistance : std::numeric_limits<f32>::infinity();
    NodeId best = kInvalidNode;
    const i32 maxRing = std::max(w, h) + 2;
    auto visit = [&](i32 x, i32 y) {
        if (!g.passable(x, y, f)) {
            return;
        }
        const f32 dx = o.x + (static_cast<f32>(x) + 0.5f) * cs - q.x;
        const f32 dy = o.y + (static_cast<f32>(y) + 0.5f) * cs - q.y;
        const f32 d2 = dx * dx + dy * dy;
        const NodeId n = g.nodeOf(x, y);
        if (d2 < best2 || (d2 == best2 && n < best)) {
            best2 = d2;
            best = n;
        }
    };
    // 바깥에서 시작한 점은 경계까지의 거리만큼 더 넓혀야 한다
    const f32 outside = std::max({o.x - q.x, q.x - (o.x + static_cast<f32>(w) * cs), o.y - q.y,
                                  q.y - (o.y + static_cast<f32>(h) * cs), 0.f});
    for (i32 r = 0; r <= maxRing; ++r) {
        const f32 lower = std::max(static_cast<f32>(r - 1) * cs - outside, 0.f);
        if (lower * lower > best2) {
            break;
        }
        if (r == 0) {
            visit(cx, cy);
            continue;
        }
        for (i32 x = cx - r; x <= cx + r; ++x) {
            visit(x, cy - r);
            visit(x, cy + r);
        }
        for (i32 y = cy - r + 1; y <= cy + r - 1; ++y) {
            visit(cx - r, y);
            visit(cx + r, y);
        }
    }
    return best;
}

struct GraphUsable {
    const LayerSnapshot* layer;
    const QueryFilter* filter;
    bool operator()(u32 n) const noexcept {
        return filter->allows(layer->graph->nodeArea(n)) && layer->nodeState[n] == 0;
    }
};

NodeId nearestGraphNode(const LayerSnapshot& l, Vec3 p, f32 maxDistance, const QueryFilter& f) noexcept {
    return l.graph->pointIndex().nearest(p, maxDistance, GraphUsable{&l, &f});
}

template <class Domain>
void collectRegion(const Domain& d, NodeId start, u32 maxNodes, SearchScratch& s, std::vector<NodeId>& out,
                   const auto& accept) {
    s.begin(d.nodeCount());
    out.clear();
    s.open(start, 0.f, kInvalidNode);
    out.push_back(start);
    for (usize head = 0; head < out.size() && out.size() < maxNodes; ++head) {
        d.forEachNeighbor(out[head], [&](NodeId m, f32) {
            if (!s.seen(m) && out.size() < maxNodes && accept(m)) {
                s.open(m, 0.f, kInvalidNode);
                out.push_back(m);
            }
        });
    }
}

void stringPull(const GridMap& g, std::vector<Vec3>& pts, const QueryFilter& f) {
    if (pts.size() <= 2) {
        return;
    }
    std::vector<Vec3> out;
    out.reserve(pts.size());
    out.push_back(pts[0]);
    usize i = 0;
    while (i + 1 < pts.size()) {
        usize j = pts.size() - 1;
        while (j > i + 1 && !gridLineOfSight(g, pts[i], pts[j], f)) {
            --j;
        }
        out.push_back(pts[j]);
        i = j;
    }
    pts.swap(out);
}

} // namespace

NavQuery::NavQuery(std::shared_ptr<const WorldSnapshot> snapshot) noexcept : m_snapshot(std::move(snapshot)) {}

PathResult NavQuery::findPath(const PathRequest& request, const std::atomic<bool>* cancel) const {
    PathResult r;
    findPath(request, r, cancel);
    return r;
}

PathResult NavQuery::findPartialPath(const PathRequest& request) const {
    PathRequest req = request;
    req.options.allowPartial = true;
    return findPath(req);
}

void NavQuery::findPath(const PathRequest& req, PathResult& out, const std::atomic<bool>* cancel) const {
#if defined(NAVORYTA_PROFILING)
    const auto t0 = std::chrono::steady_clock::now();
#endif
    out.clear();
    out.revision = m_snapshot->revision();
    out.layer = req.layer;
    auto fail = [&](FailureReason why) {
        out.status = why == FailureReason::Cancelled ? PathStatus::Cancelled : PathStatus::Failed;
        out.reason = why;
    };
    const PathQueryOptions& opt = req.options;
    const LayerSnapshot* layer = m_snapshot->layer(req.layer);
    try {
        if (layer == nullptr) {
            fail(FailureReason::InvalidLayer);
        } else if (!isFinite(req.start) || !isFinite(req.goal) || !req.filter.valid() ||
                   (opt.algorithm == Algorithm::WeightedAStar && !(opt.heuristicWeight >= 1.f)) ||
                   !std::isfinite(opt.heuristicWeight) || !(opt.snapDistance >= 0.f) ||
                   (opt.heuristic == HeuristicKind::Custom && opt.customHeuristic.fn == nullptr)) {
            fail(FailureReason::InvalidArgument);
        } else {
            const f32 weight = opt.algorithm == Algorithm::Dijkstra       ? 0.f
                               : opt.algorithm == Algorithm::WeightedAStar ? opt.heuristicWeight
                                                                           : 1.f;
            const SearchLimits limits{opt.maxExpansions, opt.timeLimitMilliseconds, cancel};
            SearchScratch& scratch = threadScratch();
            SearchOutcome so;
            if (layer->kind == LayerKind::Grid) {
                const GridMap& g = layer->grid;
                const CellCoord cs = g.cellOf(req.start);
                const CellCoord cg = g.cellOf(req.goal);
                NodeId sn = g.passable(cs.x, cs.y, req.filter) ? g.nodeOf(cs.x, cs.y) : kInvalidNode;
                NodeId gn = g.passable(cg.x, cg.y, req.filter) ? g.nodeOf(cg.x, cg.y) : kInvalidNode;
                const bool startSnapped = sn == kInvalidNode;
                const bool goalSnapped = gn == kInvalidNode;
                if (startSnapped && opt.snapDistance > 0.f) {
                    sn = nearestWalkableCell(g, req.start, opt.snapDistance, req.filter);
                }
                if (goalSnapped && opt.snapDistance > 0.f) {
                    gn = nearestWalkableCell(g, req.goal, opt.snapDistance, req.filter);
                }
                if (sn == kInvalidNode) {
                    fail(FailureReason::StartUnavailable);
                } else if (gn == kInvalidNode) {
                    fail(FailureReason::GoalUnavailable);
                } else {
                    const GridSearchDomain dom(g, req.filter, gn, opt.connectivity == GridConnectivity::Eight,
                                               opt.cornerCutting, opt.heuristic, opt.customHeuristic);
                    so = searchPath(dom, sn, gn, weight, opt.allowPartial, limits, scratch, out.nodes);
                    out.status = so.status;
                    out.reason = so.reason;
                    out.cost = so.cost;
                    out.nodesExpanded = so.expanded;
                    if (!out.nodes.empty()) {
                        const usize n = out.nodes.size();
                        out.points.reserve(n + 1);
                        out.points.push_back(startSnapped ? g.cellCenter(g.coordOf(sn).x, g.coordOf(sn).y)
                                                          : projectToGrid(g, req.start));
                        for (usize k = 1; k < n; ++k) {
                            const CellCoord c = g.coordOf(out.nodes[k]);
                            out.points.push_back(g.cellCenter(c.x, c.y));
                        }
                        if (out.status == PathStatus::Success && !goalSnapped) {
                            if (n > 1) {
                                out.points.back() = projectToGrid(g, req.goal);
                            } else {
                                out.points.push_back(projectToGrid(g, req.goal));
                            }
                        } else if (out.status == PathStatus::Success && n == 1) {
                            const CellCoord c = g.coordOf(gn);
                            out.points.push_back(g.cellCenter(c.x, c.y));
                        }
                        if (opt.smoothing == PathSmoothing::LineOfSight && out.points.size() > 2) {
                            stringPull(g, out.points, req.filter);
                            out.smoothed = true;
                        }
                    }
                }
            } else {
                const Graph& gr = *layer->graph;
                const NodeId sn = nearestGraphNode(*layer, req.start, opt.snapDistance, req.filter);
                const NodeId gn = nearestGraphNode(*layer, req.goal, opt.snapDistance, req.filter);
                if (sn == kInvalidNode) {
                    fail(FailureReason::StartUnavailable);
                } else if (gn == kInvalidNode) {
                    fail(FailureReason::GoalUnavailable);
                } else {
                    const GraphSearchDomain dom(gr, &layer->nodeState, req.filter, gn, opt.heuristic,
                                                opt.customHeuristic);
                    so = searchPath(dom, sn, gn, weight, opt.allowPartial, limits, scratch, out.nodes);
                    out.status = so.status;
                    out.reason = so.reason;
                    out.cost = so.cost;
                    out.nodesExpanded = so.expanded;
                    if (!out.nodes.empty()) {
                        constexpr f32 eps2 = 1e-12f;
                        const Vec3 s0 = gr.position(out.nodes.front());
                        const Vec3 ds = req.start - s0;
                        out.points.reserve(out.nodes.size() + 2);
                        if (axiontela::dot(ds, ds) > eps2) {
                            out.points.push_back(req.start);
                            out.nodePointOffset = 1;
                        }
                        for (NodeId v : out.nodes) {
                            out.points.push_back(gr.position(v));
                        }
                        const Vec3 dg = req.goal - gr.position(out.nodes.back());
                        if (out.status == PathStatus::Success && axiontela::dot(dg, dg) > eps2) {
                            out.points.push_back(req.goal);
                        }
                    }
                }
            }
            out.distance = calculatePathDistance(out.points);
        }
    } catch (const std::bad_alloc&) {
        out.points.clear();
        out.nodes.clear();
        fail(FailureReason::OutOfMemory);
    }
#if defined(NAVORYTA_PROFILING)
    out.computeMilliseconds =
        std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
#endif
}

bool NavQuery::isReachable(LayerHandle layer, Vec3 start, Vec3 goal, const QueryFilter& filter,
                           GridConnectivity connectivity) const {
    PathRequest req;
    req.layer = layer;
    req.start = start;
    req.goal = goal;
    req.filter = filter;
    req.options.connectivity = connectivity;
    PathResult r;
    findPath(req, r);
    return r.status == PathStatus::Success;
}

Result<NearestPoint> NavQuery::findNearestPoint(LayerHandle layerH, Vec3 p, f32 maxDistance,
                                                const QueryFilter& filter) const {
    const LayerSnapshot* l = m_snapshot->layer(layerH);
    if (l == nullptr) {
        return noLayer();
    }
    if (!isFinite(p)) {
        return makeError(ErrorCode::InvalidArgument, "point is not finite");
    }
    NearestPoint np;
    if (l->kind == LayerKind::Grid) {
        const GridMap& g = l->grid;
        const CellCoord c = g.cellOf(p);
        if (g.passable(c.x, c.y, filter)) {
            np.node = g.nodeOf(c.x, c.y);
            np.point = projectToGrid(g, p);
        } else {
            np.node = nearestWalkableCell(g, p, maxDistance, filter);
            if (np.node == kInvalidNode) {
                return makeError(ErrorCode::NotFound, "no walkable cell within distance");
            }
            const CellCoord cc = g.coordOf(np.node);
            np.point = g.cellCenter(cc.x, cc.y);
        }
    } else {
        np.node = nearestGraphNode(*l, p, maxDistance, filter);
        if (np.node == kInvalidNode) {
            return makeError(ErrorCode::NotFound, "no usable node within distance");
        }
        np.point = l->graph->position(np.node);
    }
    np.distance = distance(p, np.point);
    return np;
}

Result<NearestPoint> NavQuery::findRandomPoint(LayerHandle layerH, u64 seed, const QueryFilter& filter) const {
    const LayerSnapshot* l = m_snapshot->layer(layerH);
    if (l == nullptr) {
        return noLayer();
    }
    axiontela::random::CounterRng rng(seed);
    NearestPoint np;
    if (l->kind == LayerKind::Grid) {
        const GridMap& g = l->grid;
        const u32 n = g.cellCount();
        NodeId pick = kInvalidNode;
        for (u32 attempt = 0; attempt < 64 && pick == kInvalidNode; ++attempt) {
            const NodeId c = rng.below(n);
            if (gridPassable(g, c, filter)) {
                pick = c;
            }
        }
        if (pick == kInvalidNode) { // 통행 셀이 드물다 — 무작위 시작점부터 순서대로 훑는다 (결정적)
            const NodeId start = rng.below(n);
            for (u32 k = 0; k < n && pick == kInvalidNode; ++k) {
                const NodeId c = (start + k) % n;
                if (gridPassable(g, c, filter)) {
                    pick = c;
                }
            }
        }
        if (pick == kInvalidNode) {
            return makeError(ErrorCode::NotFound, "no walkable cell");
        }
        const CellCoord cc = g.coordOf(pick);
        const Aabb b = g.cellBounds(cc.x, cc.y);
        const Vec2 lo = toPlane(b.min, g.up());
        const f32 u = rng.unitF32();
        const f32 v = rng.unitF32();
        np.node = pick;
        np.point = fromPlane(Vec2{lo.x + u * g.cellSize(), lo.y + v * g.cellSize()}, g.planeHeight(), g.up());
    } else {
        const u32 n = l->graph->nodeCount();
        const GraphUsable usable{l, &filter};
        NodeId pick = kInvalidNode;
        if (n > 0) {
            const NodeId start = rng.below(n);
            for (u32 k = 0; k < n && pick == kInvalidNode; ++k) {
                const NodeId c = (start + k) % n;
                if (usable(c)) {
                    pick = c;
                }
            }
        }
        if (pick == kInvalidNode) {
            return makeError(ErrorCode::NotFound, "no usable node");
        }
        np.node = pick;
        np.point = l->graph->position(pick);
    }
    return np;
}

Result<NearestPoint> NavQuery::findRandomReachablePoint(LayerHandle layerH, Vec3 origin, f32 radius, u64 seed,
                                                        const QueryFilter& filter, u32 maxNodes) const {
    const LayerSnapshot* l = m_snapshot->layer(layerH);
    if (l == nullptr) {
        return noLayer();
    }
    auto region = getConnectedRegion(layerH, origin, filter, std::max<u32>(maxNodes, 1));
    if (!region) {
        return std::unexpected(region.error());
    }
    std::vector<NodeId>& nodes = *region;
    if (radius > 0.f) {
        const f32 r2 = radius * radius;
        std::erase_if(nodes, [&](NodeId n) {
            Vec3 p;
            if (l->kind == LayerKind::Grid) {
                const CellCoord c = l->grid.coordOf(n);
                p = l->grid.cellCenter(c.x, c.y);
                p = fromPlane(toPlane(p, l->grid.up()), heightOf(origin, l->grid.up()), l->grid.up());
            } else {
                p = l->graph->position(n);
            }
            const Vec3 d = p - origin;
            return axiontela::dot(d, d) > r2;
        });
    }
    if (nodes.empty()) {
        return makeError(ErrorCode::NotFound, "no reachable point within radius");
    }
    axiontela::random::CounterRng rng(seed);
    NearestPoint np;
    np.node = nodes[rng.below(static_cast<u32>(nodes.size()))];
    if (l->kind == LayerKind::Grid) {
        const CellCoord cc = l->grid.coordOf(np.node);
        np.point = l->grid.cellCenter(cc.x, cc.y);
    } else {
        np.point = l->graph->position(np.node);
    }
    np.distance = distance(origin, np.point);
    return np;
}

bool NavQuery::isWalkable(LayerHandle layerH, Vec3 p, const QueryFilter& filter, f32 graphTolerance) const {
    const LayerSnapshot* l = m_snapshot->layer(layerH);
    if (l == nullptr || !isFinite(p)) {
        return false;
    }
    if (l->kind == LayerKind::Grid) {
        const CellCoord c = l->grid.cellOf(p);
        return l->grid.passable(c.x, c.y, filter);
    }
    return nearestGraphNode(*l, p, std::max(graphTolerance, 1e-6f), filter) != kInvalidNode;
}

Result<Vec3> NavQuery::projectPoint(LayerHandle layerH, Vec3 p, f32 maxDistance, const QueryFilter& filter) const {
    auto np = findNearestPoint(layerH, p, maxDistance, filter);
    if (!np) {
        return std::unexpected(np.error());
    }
    return np->point;
}

Result<f32> NavQuery::calculatePathCost(LayerHandle layerH, std::span<const NodeId> nodes, const QueryFilter& filter,
                                        GridConnectivity connectivity, bool cornerCutting) const {
    const LayerSnapshot* l = m_snapshot->layer(layerH);
    if (l == nullptr) {
        return noLayer();
    }
    if (nodes.empty()) {
        return 0.f;
    }
    f32 total = 0.f;
    auto walk = [&](const auto& dom, u32 count) -> Result<f32> {
        for (usize k = 0; k + 1 < nodes.size(); ++k) {
            if (nodes[k] >= count || nodes[k + 1] >= count) {
                return makeError(ErrorCode::OutOfRange, "node out of range");
            }
            f32 step = -1.f;
            dom.forEachNeighbor(nodes[k], [&](NodeId m, f32 c) {
                if (m == nodes[k + 1] && (step < 0.f || c < step)) {
                    step = c;
                }
            });
            if (step < 0.f) {
                return makeError(ErrorCode::ValidationFailed, "path step is not traversable",
                                 "step " + std::to_string(k));
            }
            total += step;
        }
        return total;
    };
    if (l->kind == LayerKind::Grid) {
        const GridMap& g = l->grid;
        const GridSearchDomain dom(g, filter, nodes.back() < g.cellCount() ? nodes.back() : 0,
                                   connectivity == GridConnectivity::Eight, cornerCutting, HeuristicKind::Zero);
        return walk(dom, g.cellCount());
    }
    const GraphSearchDomain dom(*l->graph, &l->nodeState, filter,
                                nodes.back() < l->graph->nodeCount() ? nodes.back() : 0, HeuristicKind::Zero);
    return walk(dom, l->graph->nodeCount());
}

f32 NavQuery::calculatePathDistance(std::span<const Vec3> points) noexcept {
    f32 d = 0.f;
    for (usize i = 1; i < points.size(); ++i) {
        d += distance(points[i - 1], points[i]);
    }
    return d;
}

PathValidation NavQuery::validatePath(const PathResult& path, const QueryFilter& filter, u32 fromPoint,
                                      bool cornerCutting, u32 endPoint) const {
    PathValidation v;
    const LayerSnapshot* l = m_snapshot->layer(path.layer);
    if (l == nullptr) {
        v.reason = FailureReason::InvalidLayer;
        return v;
    }
    const u32 np = static_cast<u32>(path.points.size());
    if (np == 0) {
        v.reason = FailureReason::InvalidArgument;
        return v;
    }
    if (fromPoint >= np) {
        fromPoint = np - 1;
    }
    // 검사할 마지막 점 (포함) — 구간 k 는 점 k → k + 1
    const u32 lastPoint = endPoint < np ? std::max(endPoint, fromPoint) : np - 1;
    auto invalidAt = [&](u32 point, FailureReason why) {
        v.valid = false;
        v.firstInvalidPoint = point;
        v.reason = why;
        return v;
    };
    if (l->kind == LayerKind::Grid) {
        const GridMap& g = l->grid;
        if (!path.smoothed && cornerCutting) {
            // 노드 단위: 점 k ↔ 노드 k (시작점은 노드 0 의 셀 안)
            const usize nodeEnd = std::min<usize>(path.nodes.size(), static_cast<usize>(lastPoint) + 1);
            for (u32 k = fromPoint; k < nodeEnd; ++k) {
                if (path.nodes[k] >= g.cellCount() || !gridPassable(g, path.nodes[k], filter)) {
                    return invalidAt(k > 0 ? k - 1 : 0, FailureReason::Unreachable);
                }
                if (k + 1 < nodeEnd) {
                    const CellCoord a = g.coordOf(path.nodes[k]);
                    const CellCoord b = g.coordOf(path.nodes[k + 1]);
                    const i32 dx = b.x - a.x;
                    const i32 dy = b.y - a.y;
                    if (std::abs(dx) > 1 || std::abs(dy) > 1) {
                        return invalidAt(k, FailureReason::InvalidArgument);
                    }
                    if (dx != 0 && dy != 0 && !g.passable(a.x + dx, a.y, filter) && !g.passable(a.x, a.y + dy, filter)) {
                        return invalidAt(k, FailureReason::Unreachable);
                    }
                }
            }
        } else {
            for (u32 k = fromPoint; k < lastPoint; ++k) {
                if (!gridLineOfSight(g, path.points[k], path.points[k + 1], filter)) {
                    return invalidAt(k, FailureReason::Unreachable);
                }
            }
            if (np == 1) {
                const CellCoord c = g.cellOf(path.points[0]);
                if (!g.passable(c.x, c.y, filter)) {
                    return invalidAt(0, FailureReason::Unreachable);
                }
            }
        }
    } else {
        const Graph& gr = *l->graph;
        const GraphUsable usable{l, &filter};
        const u32 first = fromPoint > path.nodePointOffset ? fromPoint - path.nodePointOffset : 0;
        const usize nodeEnd = std::min<usize>(path.nodes.size(),
                                              lastPoint >= path.nodePointOffset ? lastPoint - path.nodePointOffset + 1 : 1);
        for (u32 k = first; k < nodeEnd; ++k) {
            const NodeId n = path.nodes[k];
            if (n >= gr.nodeCount() || !usable(n)) {
                return invalidAt(k + path.nodePointOffset > 0 ? k + path.nodePointOffset - 1 : 0,
                                 FailureReason::Unreachable);
            }
            if (k + 1 < nodeEnd) {
                const u32 e = gr.findEdge(n, path.nodes[k + 1]);
                if (e == Graph::kNoEdge || !filter.allows(gr.edgeAreas()[e])) {
                    return invalidAt(k + path.nodePointOffset, FailureReason::Unreachable);
                }
            }
        }
    }
    v.valid = true;
    v.firstInvalidPoint = np;
    return v;
}

void NavQuery::smoothPath(LayerHandle layerH, std::vector<Vec3>& points, const QueryFilter& filter) const {
    const LayerSnapshot* l = m_snapshot->layer(layerH);
    if (l != nullptr && l->kind == LayerKind::Grid) {
        stringPull(l->grid, points, filter);
    }
}

Result<RaycastResult> NavQuery::raycast(LayerHandle layerH, Vec3 from, Vec3 to, const QueryFilter& filter) const {
    const LayerSnapshot* l = m_snapshot->layer(layerH);
    if (l == nullptr) {
        return noLayer();
    }
    if (l->kind != LayerKind::Grid) {
        return makeError(ErrorCode::Unsupported, "raycast is supported on grid layers only (graph: 0.2.0)");
    }
    if (!isFinite(from) || !isFinite(to)) {
        return makeError(ErrorCode::InvalidArgument, "ray endpoints are not finite");
    }
    const GridRaycastHit h = gridRaycast(l->grid, from, to, filter);
    RaycastResult r;
    r.hit = h.hit;
    r.t = h.t;
    r.point = h.point;
    r.node = h.hit && l->grid.inBounds(h.cell.x, h.cell.y) ? l->grid.nodeOf(h.cell.x, h.cell.y) : kInvalidNode;
    return r;
}

bool NavQuery::hasLineOfSight(LayerHandle layerH, Vec3 from, Vec3 to, const QueryFilter& filter) const {
    auto r = raycast(layerH, from, to, filter);
    return r && !r->hit;
}

Result<std::vector<NodeId>> NavQuery::getConnectedRegion(LayerHandle layerH, Vec3 p, const QueryFilter& filter,
                                                         u32 maxNodes, GridConnectivity connectivity) const {
    const LayerSnapshot* l = m_snapshot->layer(layerH);
    if (l == nullptr) {
        return noLayer();
    }
    if (!isFinite(p)) {
        return makeError(ErrorCode::InvalidArgument, "point is not finite");
    }
    std::vector<NodeId> out;
    try {
        SearchScratch& s = threadScratch();
        if (l->kind == LayerKind::Grid) {
            const GridMap& g = l->grid;
            const CellCoord c = g.cellOf(p);
            if (!g.passable(c.x, c.y, filter)) {
                return makeError(ErrorCode::NotFound, "point is not on a walkable cell");
            }
            const NodeId start = g.nodeOf(c.x, c.y);
            const GridSearchDomain dom(g, filter, start, connectivity == GridConnectivity::Eight, false,
                                       HeuristicKind::Zero);
            collectRegion(dom, start, maxNodes, s, out, [](NodeId) { return true; });
        } else {
            const NodeId start = nearestGraphNode(*l, p, 0.f, filter);
            if (start == kInvalidNode) {
                return makeError(ErrorCode::NotFound, "no usable node");
            }
            const GraphSearchDomain dom(*l->graph, &l->nodeState, filter, start, HeuristicKind::Zero);
            collectRegion(dom, start, maxNodes, s, out, [](NodeId) { return true; });
        }
    } catch (const std::bad_alloc&) {
        return makeError(ErrorCode::OutOfMemory, "getConnectedRegion: out of memory");
    }
    std::sort(out.begin(), out.end());
    return out;
}

Result<std::vector<NodeId>> NavQuery::queryNodes(LayerHandle layerH, const Aabb& box, const QueryFilter& filter) const {
    const LayerSnapshot* l = m_snapshot->layer(layerH);
    if (l == nullptr) {
        return noLayer();
    }
    std::vector<NodeId> out;
    if (box.empty()) {
        return out;
    }
    if (l->kind == LayerKind::Grid) {
        const GridMap& g = l->grid;
        const f32 h = g.planeHeight();
        if (h < heightOf(box.min, g.up()) || h > heightOf(box.max, g.up())) {
            return out;
        }
        const Vec2 o = toPlane(g.origin(), g.up());
        const Vec2 lo = toPlane(box.min, g.up());
        const Vec2 hi = toPlane(box.max, g.up());
        const f32 inv = 1.f / g.cellSize();
        const f32 w = static_cast<f32>(g.width() - 1);
        const f32 hgt = static_cast<f32>(g.height() - 1);
        const i32 x0 = static_cast<i32>(std::clamp(std::floor((lo.x - o.x) * inv), 0.f, w));
        const i32 x1 = static_cast<i32>(std::clamp(std::floor((hi.x - o.x) * inv), -1.f, w));
        const i32 y0 = static_cast<i32>(std::clamp(std::floor((lo.y - o.y) * inv), 0.f, hgt));
        const i32 y1 = static_cast<i32>(std::clamp(std::floor((hi.y - o.y) * inv), -1.f, hgt));
        if (hi.x < o.x || hi.y < o.y) {
            return out;
        }
        for (i32 y = y0; y <= y1; ++y) {
            for (i32 x = x0; x <= x1; ++x) {
                if (g.passable(x, y, filter)) {
                    out.push_back(g.nodeOf(x, y));
                }
            }
        }
    } else {
        const GraphUsable usable{l, &filter};
        l->graph->pointIndex().forEachInAabb(box, [&](u32 n) {
            if (usable(n)) {
                out.push_back(n);
            }
        });
        std::sort(out.begin(), out.end());
    }
    return out;
}

std::vector<ObstacleSnapshot> NavQuery::queryObstacles(const Aabb& box) const {
    std::vector<ObstacleSnapshot> out;
    for (const ObstacleSnapshot& o : m_snapshot->obstacles()) {
        if (obstacleBounds(o.desc, m_snapshot->up()).overlaps(box)) {
            out.push_back(o);
        }
    }
    return out;
}

} // namespace navoryta
