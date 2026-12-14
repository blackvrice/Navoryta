#include <navoryta/agent/AgentSystem.hpp>

#include <algorithm>
#include <cmath>
#include <new>

#include <navoryta/core/SlotMap.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

std::string_view agentStateName(AgentState s) noexcept {
    switch (s) {
    case AgentState::Idle:
        return "Idle";
    case AgentState::RequestingPath:
        return "RequestingPath";
    case AgentState::Moving:
        return "Moving";
    case AgentState::Waiting:
        return "Waiting";
    case AgentState::Blocked:
        return "Blocked";
    case AgentState::Replanning:
        return "Replanning";
    case AgentState::Arrived:
        return "Arrived";
    case AgentState::Unreachable:
        return "Unreachable";
    case AgentState::Suspended:
        return "Suspended";
    case AgentState::Failed:
        return "Failed";
    }
    return "Unknown";
}

namespace {

// 매 프레임 도는 값 (밀집 배열 — 캐시 친화)
struct AgentHot {
    Vec3 position{};
    Vec3 velocity{};
    Vec3 desired{};
    Vec3 direction{1.f, 0.f, 0.f};
    AgentState state = AgentState::Idle;
};

// 가끔 쓰는 값 (같은 밀집 번호의 별도 배열)
struct AgentCold {
    AgentParams params;
    Vec3 destination{};
    PathResult path;
    u32 waypoint = 0;
    Aabb pathBounds{};
    QueryHandle query{};
    AgentState suspendedFrom = AgentState::Idle;
    FailureReason lastFailure = FailureReason::None;
    u32 partialRetries = 0;
    f32 timer = 0.f; // Waiting · Blocked 대기, 주기 재탐색
    bool hasPath = false;
};

bool paramsValid(const AgentParams& p) noexcept {
    auto ok = [](f32 v) { return std::isfinite(v) && v >= 0.f; };
    return ok(p.radius) && ok(p.height) && ok(p.maxSpeed) && ok(p.maxAcceleration) && ok(p.maxDeceleration) &&
           ok(p.turnSpeed) && ok(p.arrivalDistance) && ok(p.waypointRadius) && ok(p.repath.interval) &&
           ok(p.repath.retryDelay) && p.filter.valid();
}

Vec3 limitLength(Vec3 v, f32 maxLen) noexcept {
    const f32 l2 = axiontela::dot(v, v);
    if (l2 > maxLen * maxLen && l2 > 0.f) {
        return v * (maxLen / std::sqrt(l2));
    }
    return v;
}

// a 방향을 b 방향으로 최대 maxAngle 만큼 돌린 단위 벡터
Vec3 rotateToward(Vec3 a, Vec3 b, f32 maxAngle) noexcept {
    const f32 c = std::clamp(axiontela::dot(a, b), -1.f, 1.f);
    const f32 angle = std::acos(c);
    if (angle <= maxAngle || angle <= 1e-6f) {
        return b;
    }
    const f32 t = maxAngle / angle;
    Vec3 v = a * (1.f - t) + b * t;
    const f32 l = axiontela::length(v);
    if (l <= 1e-6f) { // 정반대 방향 — 수직 축으로 조금 돌린다
        v = Vec3{-a.z, a.y, a.x};
        return v;
    }
    return v / l;
}

std::unexpected<Error> notFound() {
    return makeError(ErrorCode::NotFound, "agent not found");
}

} // namespace

struct AgentSystem::Impl {
    NavWorld* world = nullptr;
    PathScheduler* scheduler = nullptr;
    AgentSystemDesc desc;
    SlotMap<AgentHot, AgentTag> hot;
    std::vector<AgentCold> cold; // hot 의 밀집 번호와 같은 순서
    Revision seenRevision = 0;
    std::vector<Aabb> changes;
    AgentStats counters;

    void request(AgentHot& h, AgentCold& c, AgentState as) {
        if (c.query.valid()) {
            scheduler->release(c.query);
        }
        PathRequest req;
        req.layer = c.params.layer;
        req.start = h.position;
        req.goal = c.destination;
        req.filter = c.params.filter;
        req.options = c.params.pathOptions;
        c.query = scheduler->submit(req, c.params.pathPriority);
        h.state = as;
        ++counters.pathRequests;
        if (as == AgentState::Replanning) {
            ++counters.replans;
        }
        if (!c.query.valid()) {
            h.state = AgentState::Failed;
            c.lastFailure = FailureReason::OutOfMemory;
        }
    }

    void clearPath(AgentCold& c) {
        c.path.clear();
        c.hasPath = false;
        c.waypoint = 0;
        c.pathBounds = Aabb{};
    }

    void acceptResult(AgentHot& h, AgentCold& c, PathResult&& r) {
        c.query = {};
        c.lastFailure = r.reason;
        switch (r.status) {
        case PathStatus::Success:
        case PathStatus::Partial: {
            const bool partial = r.status == PathStatus::Partial;
            c.path = std::move(r);
            c.hasPath = true;
            c.waypoint = c.path.points.size() > 1 ? 1u : 0u;
            c.pathBounds = Aabb{};
            for (const Vec3& p : c.path.points) {
                c.pathBounds.expand(p);
            }
            c.pathBounds = c.pathBounds.inflated(c.params.radius + 1e-3f);
            if (!partial) {
                c.partialRetries = 0;
            }
            c.timer = c.params.repath.interval;
            h.state = AgentState::Moving;
            return;
        }
        case PathStatus::Cancelled:
            return; // 새 목적지 · stop 으로 버린 요청 — 상태는 이미 바뀌었다
        case PathStatus::Failed:
            clearPath(c);
            switch (r.reason) {
            case FailureReason::Unreachable:
            case FailureReason::GoalUnavailable:
            case FailureReason::ExpansionLimit:
            case FailureReason::TimeLimit:
                h.state = AgentState::Unreachable;
                break;
            case FailureReason::StartUnavailable:
                h.state = AgentState::Blocked;
                c.timer = c.params.repath.retryDelay;
                break;
            default:
                h.state = AgentState::Failed;
                break;
            }
            return;
        }
    }

    void steer(AgentHot& h, AgentCold& c, f32 dt) {
        const AgentParams& p = c.params;
        h.desired = Vec3{};
        if (h.state != AgentState::Moving || !c.hasPath || c.path.points.empty()) {
            return;
        }
        const auto& pts = c.path.points;
        const f32 wpRadius = p.waypointRadius > 0.f ? p.waypointRadius : p.radius;
        // 지나간 경유점을 건너뛴다 (한 프레임에 여러 개도)
        while (c.waypoint + 1 < pts.size() && distance(h.position, pts[c.waypoint]) <= wpRadius) {
            ++c.waypoint;
        }
        const bool last = c.waypoint + 1 >= pts.size();
        const Vec3 target = pts[std::min<usize>(c.waypoint, pts.size() - 1)];
        const Vec3 to = target - h.position;
        const f32 dist = axiontela::length(to);
        if (last && dist <= p.arrivalDistance) {
            if (c.path.status == PathStatus::Success) {
                h.state = AgentState::Arrived;
            } else if (c.partialRetries < p.repath.maxPartialRetries) {
                ++c.partialRetries;
                h.state = AgentState::Waiting;
                c.timer = p.repath.retryDelay;
            } else {
                h.state = AgentState::Unreachable;
                c.lastFailure = c.path.reason;
            }
            return;
        }
        if (dist <= 1e-6f) {
            return;
        }
        f32 speed = p.maxSpeed;
        if (last && p.maxDeceleration > 0.f) { // Arrive: 감속 거리 안에서 v = √(2·a·d)
            speed = std::min(speed, std::sqrt(2.f * p.maxDeceleration * dist));
        }
        if (dt > 0.f) {
            speed = std::min(speed, dist / dt); // 한 프레임에 넘어가지 않게
        }
        h.desired = to * (speed / dist);
    }

    void integrate(AgentHot& h, const AgentParams& p, f32 dt) {
        if (!p.integratePosition || dt <= 0.f) {
            return;
        }
        const Vec3 dv = h.desired - h.velocity;
        const bool slowing = axiontela::dot(h.desired, h.desired) < axiontela::dot(h.velocity, h.velocity);
        const f32 a = slowing ? p.maxDeceleration : p.maxAcceleration;
        Vec3 v = a > 0.f ? h.velocity + limitLength(dv, a * dt) : h.desired;
        f32 speed = axiontela::length(v);
        if (speed > 1e-6f) {
            Vec3 dir = v / speed;
            if (p.turnSpeed > 0.f) {
                dir = rotateToward(h.direction, dir, p.turnSpeed * dt);
                v = dir * speed;
            }
            h.direction = dir;
        } else {
            v = Vec3{};
        }
        h.velocity = v;
        h.position += v * dt;
    }
};

AgentSystem::AgentSystem(NavWorld& world, PathScheduler& scheduler, const AgentSystemDesc& desc)
    : m(std::make_unique<Impl>()) {
    m->world = &world;
    m->scheduler = &scheduler;
    m->desc = desc;
    m->seenRevision = world.revision();
}

AgentSystem::~AgentSystem() {
    for (const AgentCold& c : m->cold) {
        if (c.query.valid()) {
            m->scheduler->release(c.query);
        }
    }
}

Result<AgentHandle> AgentSystem::addAgent(const AgentParams& params, Vec3 position) {
    if (!isFinite(position) || !paramsValid(params)) {
        return makeError(ErrorCode::InvalidArgument, "invalid agent parameters or position");
    }
    if (!m->world->hasLayer(params.layer)) {
        return makeError(ErrorCode::NotFound, "addAgent: unknown navigation layer");
    }
    if (m->desc.maxAgents != 0 && m->hot.size() >= m->desc.maxAgents) {
        return makeError(ErrorCode::OutOfRange, "maxAgents reached");
    }
    try {
        AgentHot h;
        h.position = position;
        const AgentHandle handle = m->hot.emplace(h);
        if (!handle.valid()) {
            return makeError(ErrorCode::OutOfRange, "too many agents");
        }
        AgentCold c;
        c.params = params;
        c.destination = position;
        m->cold.push_back(std::move(c));
        return handle;
    } catch (const std::bad_alloc&) {
        return makeError(ErrorCode::OutOfMemory, "addAgent: out of memory");
    }
}

bool AgentSystem::removeAgent(AgentHandle h) {
    const u32 d = m->hot.denseIndex(h);
    if (d == SlotMap<AgentHot, AgentTag>::kNone) {
        return false;
    }
    if (m->cold[d].query.valid()) {
        m->scheduler->release(m->cold[d].query);
    }
    // SlotMap 과 같은 swap-remove 를 cold 에도
    if (d + 1 != m->cold.size()) {
        m->cold[d] = std::move(m->cold.back());
    }
    m->cold.pop_back();
    m->hot.remove(h);
    return true;
}

usize AgentSystem::agentCount() const noexcept {
    return m->hot.size();
}

bool AgentSystem::contains(AgentHandle h) const noexcept {
    return m->hot.contains(h);
}

AgentHandle AgentSystem::handleAt(usize index) const noexcept {
    return m->hot.handleAt(index);
}

Result<void> AgentSystem::setDestination(AgentHandle h, Vec3 destination) {
    const u32 d = m->hot.denseIndex(h);
    if (d == SlotMap<AgentHot, AgentTag>::kNone) {
        return notFound();
    }
    if (!isFinite(destination)) {
        return makeError(ErrorCode::InvalidArgument, "destination is not finite");
    }
    AgentHot& hot = m->hot.values()[d];
    AgentCold& c = m->cold[d];
    c.destination = destination;
    c.partialRetries = 0;
    m->clearPath(c);
    if (hot.state == AgentState::Suspended) {
        c.suspendedFrom = AgentState::RequestingPath; // resume 하면 요청한다
        return {};
    }
    m->request(hot, c, AgentState::RequestingPath);
    return {};
}

Result<void> AgentSystem::stop(AgentHandle h) {
    const u32 d = m->hot.denseIndex(h);
    if (d == SlotMap<AgentHot, AgentTag>::kNone) {
        return notFound();
    }
    AgentCold& c = m->cold[d];
    if (c.query.valid()) {
        m->scheduler->release(c.query);
        c.query = {};
    }
    m->clearPath(c);
    AgentHot& hot = m->hot.values()[d];
    hot.state = AgentState::Idle;
    hot.desired = Vec3{};
    return {};
}

Result<void> AgentSystem::suspend(AgentHandle h) {
    const u32 d = m->hot.denseIndex(h);
    if (d == SlotMap<AgentHot, AgentTag>::kNone) {
        return notFound();
    }
    AgentHot& hot = m->hot.values()[d];
    if (hot.state != AgentState::Suspended) {
        AgentCold& c = m->cold[d];
        c.suspendedFrom = hot.state;
        if (c.query.valid()) { // 진행 중인 요청은 버리고 resume 때 다시 요청한다
            m->scheduler->release(c.query);
            c.query = {};
            c.suspendedFrom = AgentState::RequestingPath;
        }
        hot.state = AgentState::Suspended;
        hot.desired = Vec3{};
        hot.velocity = Vec3{};
    }
    return {};
}

Result<void> AgentSystem::resume(AgentHandle h) {
    const u32 d = m->hot.denseIndex(h);
    if (d == SlotMap<AgentHot, AgentTag>::kNone) {
        return notFound();
    }
    AgentHot& hot = m->hot.values()[d];
    if (hot.state == AgentState::Suspended) {
        AgentCold& c = m->cold[d];
        if (c.suspendedFrom == AgentState::RequestingPath || c.suspendedFrom == AgentState::Replanning) {
            m->request(hot, c, c.suspendedFrom);
        } else {
            hot.state = c.suspendedFrom;
        }
    }
    return {};
}

Result<void> AgentSystem::setPosition(AgentHandle h, Vec3 position) {
    if (!isFinite(position)) {
        return makeError(ErrorCode::InvalidArgument, "position is not finite");
    }
    AgentHot* hot = m->hot.get(h);
    if (hot == nullptr) {
        return notFound();
    }
    hot->position = position;
    return {};
}

Result<void> AgentSystem::setVelocity(AgentHandle h, Vec3 velocity) {
    if (!isFinite(velocity)) {
        return makeError(ErrorCode::InvalidArgument, "velocity is not finite");
    }
    AgentHot* hot = m->hot.get(h);
    if (hot == nullptr) {
        return notFound();
    }
    hot->velocity = velocity;
    return {};
}

Result<void> AgentSystem::setParams(AgentHandle h, const AgentParams& params) {
    const u32 d = m->hot.denseIndex(h);
    if (d == SlotMap<AgentHot, AgentTag>::kNone) {
        return notFound();
    }
    if (!paramsValid(params)) {
        return makeError(ErrorCode::InvalidArgument, "invalid agent parameters");
    }
    if (!m->world->hasLayer(params.layer)) {
        return makeError(ErrorCode::NotFound, "setParams: unknown navigation layer");
    }
    AgentCold& c = m->cold[d];
    const bool layerChanged = !(c.params.layer == params.layer);
    c.params = params;
    AgentHot& hot = m->hot.values()[d];
    if (layerChanged && (hot.state == AgentState::Moving || hot.state == AgentState::RequestingPath ||
                         hot.state == AgentState::Replanning)) {
        m->clearPath(c);
        m->request(hot, c, AgentState::Replanning);
    }
    return {};
}

const AgentParams* AgentSystem::params(AgentHandle h) const noexcept {
    const u32 d = m->hot.denseIndex(h);
    return d == SlotMap<AgentHot, AgentTag>::kNone ? nullptr : &m->cold[d].params;
}

Result<AgentInfo> AgentSystem::info(AgentHandle h) const {
    const u32 d = m->hot.denseIndex(h);
    if (d == SlotMap<AgentHot, AgentTag>::kNone) {
        return notFound();
    }
    const AgentHot& hot = m->hot.values()[d];
    const AgentCold& c = m->cold[d];
    AgentInfo i;
    i.position = hot.position;
    i.velocity = hot.velocity;
    i.desiredVelocity = hot.desired;
    i.direction = hot.direction;
    i.destination = c.destination;
    i.state = hot.state;
    i.lastFailure = c.lastFailure;
    i.hasPath = c.hasPath;
    i.partialPath = c.hasPath && c.path.status == PathStatus::Partial;
    i.waypointIndex = c.waypoint;
    i.path = c.path.points;
    i.pathRevision = c.path.revision;
    i.userData = c.params.userData;
    return i;
}

void AgentSystem::update(f32 dt) {
    if (!(dt >= 0.f) || !std::isfinite(dt)) {
        dt = 0.f;
    }
    // World 변경 영역 (마지막으로 본 Revision 이후)
    const std::shared_ptr<const WorldSnapshot> snap = m->world->snapshot();
    bool worldChanged = false;
    bool everything = false;
    m->changes.clear();
    if (snap->revision() != m->seenRevision) {
        worldChanged = true;
        everything = !m->world->changesSince(m->seenRevision, m->changes);
        m->seenRevision = snap->revision();
    }
    std::unique_ptr<NavQuery> query; // 검증이 필요할 때만 만든다

    auto hots = m->hot.values();
    for (usize i = 0; i < hots.size(); ++i) {
        AgentHot& h = hots[i];
        AgentCold& c = m->cold[i];
        const AgentParams& p = c.params;
        if (h.state == AgentState::Suspended) {
            continue;
        }
        // 1. 경로 결과 수거
        if (c.query.valid() && (h.state == AgentState::RequestingPath || h.state == AgentState::Replanning)) {
            const QueryState qs = m->scheduler->state(c.query);
            if (qs == QueryState::Completed || qs == QueryState::Cancelled) {
                PathResult r;
                (void)m->scheduler->take(c.query, r);
                m->acceptResult(h, c, std::move(r));
            } else if (qs == QueryState::Invalid) {
                c.query = {};
                h.state = AgentState::Failed;
            }
        }
        // 2. 변경 영역과 겹치는 경로만 검증 → 막혔으면 재탐색
        if (worldChanged && p.repath.onWorldChange && h.state == AgentState::Moving && c.hasPath) {
            bool touched = everything;
            for (usize k = 0; !touched && k < m->changes.size(); ++k) {
                touched = m->changes[k].overlaps(c.pathBounds);
            }
            if (touched) {
                if (!query) {
                    query = std::make_unique<NavQuery>(snap);
                }
                ++m->counters.validations;
                // 현재 위치 → 다음 경유점 구간까지 검사하도록 지나온 점 하나를 남긴다
                const u32 from = c.waypoint > 0 ? c.waypoint - 1 : 0;
                bool valid = true;
                if (everything) {
                    valid = query->validatePath(c.path, p.filter, from, p.pathOptions.cornerCutting).valid;
                } else {
                    // 바뀐 영역과 겹치는 구간만 검사한다 (남은 경로 전체를 다시 걷지 않는다 — PERFORMANCE.md)
                    const auto& pts = c.path.points;
                    const f32 pad = p.radius + 1e-3f;
                    const u32 np = static_cast<u32>(pts.size());
                    const u32 lastSegment = np > 1 ? np - 1 : 1;
                    for (u32 k = std::min(from, np - 1); valid && k < lastSegment; ++k) {
                        Aabb seg;
                        seg.expand(pts[k]);
                        seg.expand(pts[std::min(k + 1, np - 1)]);
                        seg = seg.inflated(pad);
                        for (usize ci = 0; ci < m->changes.size(); ++ci) {
                            if (m->changes[ci].overlaps(seg)) {
                                valid = query->validatePath(c.path, p.filter, k, p.pathOptions.cornerCutting, k + 1)
                                            .valid;
                                break;
                            }
                        }
                    }
                }
                if (!valid) {
                    m->request(h, c, AgentState::Replanning);
                }
            }
        }
        // 3. 타이머 (주기 재탐색 · 재시도)
        if (h.state == AgentState::Moving && p.repath.interval > 0.f) {
            c.timer -= dt;
            if (c.timer <= 0.f) {
                m->request(h, c, AgentState::Replanning);
            }
        } else if (h.state == AgentState::Waiting || h.state == AgentState::Blocked) {
            c.timer -= dt;
            if (c.timer <= 0.f) {
                m->request(h, c, AgentState::Replanning);
            }
        }
        // 4. 조향 · 적분 (재탐색 중에도 기존 경로가 있으면 따라간다)
        if (h.state == AgentState::Replanning && c.hasPath) {
            h.state = AgentState::Moving;
            const u32 retries = c.partialRetries;
            const FailureReason lastFailure = c.lastFailure;
            m->steer(h, c, dt);
            if (h.state == AgentState::Moving) {
                h.state = AgentState::Replanning;
            } else if (h.state == AgentState::Arrived) {
                if (c.query.valid()) { // 옛 (완전한) 경로로 목표에 닿았다 — 대기 중인 재탐색은 버린다
                    m->scheduler->release(c.query);
                    c.query = {};
                }
            } else {
                // 옛 부분 경로의 끝 — 대기 중인 재탐색 결과를 기다린다 (재시도 횟수는 세지 않는다)
                h.state = AgentState::Replanning;
                c.partialRetries = retries;
                c.lastFailure = lastFailure;
                h.desired = Vec3{};
            }
        } else {
            m->steer(h, c, dt);
        }
        m->integrate(h, p, dt);
    }
}

void AgentSystem::queryNeighbors(Vec3 p, f32 radius, std::vector<AgentHandle>& out, AgentHandle exclude) const {
    if (!isFinite(p) || !(radius >= 0.f)) {
        return;
    }
    const f32 r2 = radius * radius;
    const auto hots = m->hot.values();
    for (usize i = 0; i < hots.size(); ++i) {
        const Vec3 d = hots[i].position - p;
        if (axiontela::dot(d, d) <= r2) {
            const AgentHandle h = m->hot.handleAt(i);
            if (!(h == exclude)) {
                out.push_back(h);
            }
        }
    }
}

AgentStats AgentSystem::stats() const noexcept {
    AgentStats s = m->counters;
    s.agentCount = static_cast<u32>(m->hot.size());
    for (u32& b : s.byState) {
        b = 0;
    }
    for (const AgentHot& h : m->hot.values()) {
        ++s.byState[static_cast<u32>(h.state)];
    }
    return s;
}

} // namespace navoryta
