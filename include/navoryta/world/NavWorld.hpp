#pragma once
// Navigation World (World 모듈) — 레이어 · 장애물 · Revision · 불변 Snapshot. ARCHITECTURE.md 3장.
//
//   NavWorld world({.up = UpAxis::Y});
//   auto ground = world.addGridLayer({.width = 512, .height = 512, .cellSize = 0.5f});
//   world.fillRect(*ground, 10, 10, 4, 40, 0, 0);                  // 벽
//   auto rock = world.addObstacle({.shape = ObstacleShape::Circle, .center = {30, 0, 30}, .radius = 2});
//   std::shared_ptr<const WorldSnapshot> snap = world.snapshot();  // 바뀐 것이 있으면 Revision + 1
//   NavQuery query(snap);  ...                                     // 다른 스레드에서 읽어도 된다
//
// 편집은 즉시 내부 상태에 반영되고 snapshot() 이 다음 Revision 으로 공개한다. 한 프레임의 편집 수와 무관하게
// Revision 은 한 번 오른다 (일괄 처리). 진행 중인 질의는 자기 Snapshot 을 끝까지 본다.
//
// 장애물: 등록할 때 겹치는 셀 · 노드의 차단 카운트를 올리고 그 목록을 기억한다 → 제거 · 이동은 기억한 목록만
// 되돌린다 (레이어 전체를 다시 만들지 않는다). 영향 영역은 변경 영역 기록에 남는다.
//
// 스레드 안전: NavWorld 는 한 번에 한 스레드만. WorldSnapshot 은 불변이라 동시에 읽어도 된다.

#include <deque>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <navoryta/core/CowChunkedArray.hpp>
#include <navoryta/core/SlotMap.hpp>
#include <navoryta/graph/Graph.hpp>
#include <navoryta/grid/GridMap.hpp>
#include <navoryta/obstacle/Obstacle.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

using LayerHandle = Handle<struct LayerTag>;

enum class LayerKind : u8 {
    Grid = 0,
    Graph = 1,
};

// Graph 노드 상태: 하위 15비트 = 장애물 차단 카운트, 비트 15 = 사용자가 끔. 0 이면 통행 가능.
using NodeStateArray = CowChunkedArray<u16, 12>;
inline constexpr u16 kNodeDisabledBit = 0x8000;

struct LayerSnapshot {
    LayerHandle handle{};
    LayerKind kind = LayerKind::Grid;
    GridMap grid;                        // kind == Grid
    std::shared_ptr<const Graph> graph;  // kind == Graph
    NodeStateArray nodeState;            // kind == Graph

    [[nodiscard]] Aabb bounds() const noexcept {
        return kind == LayerKind::Grid ? grid.bounds() : (graph ? graph->bounds() : Aabb{});
    }
};

struct ObstacleSnapshot {
    ObstacleHandle handle{};
    ObstacleDesc desc{};
};

class WorldSnapshot {
public:
    [[nodiscard]] Revision revision() const noexcept { return m_revision; }
    [[nodiscard]] UpAxis up() const noexcept { return m_up; }
    // 없는 레이어 · 지워진 레이어의 옛 Handle 이면 nullptr
    [[nodiscard]] const LayerSnapshot* layer(LayerHandle h) const noexcept;
    [[nodiscard]] std::span<const LayerSnapshot> layers() const noexcept { return m_layers; }
    [[nodiscard]] std::span<const ObstacleSnapshot> obstacles() const noexcept { return m_obstacles; }

private:
    friend class NavWorld;
    Revision m_revision = 0;
    UpAxis m_up = UpAxis::Y;
    std::vector<LayerSnapshot> m_layers;     // 레이어 추가 순서
    std::vector<ObstacleSnapshot> m_obstacles;
};

struct WorldDesc {
    UpAxis up = UpAxis::Y;
    u32 changeHistory = 64; // changesSince 가 기억하는 Revision 수 (1 이상)
};

struct WorldStats {
    Revision revision = 0;
    u32 layerCount = 0;
    u32 gridCellCount = 0;
    u32 graphNodeCount = 0;
    u32 graphEdgeCount = 0;
    u32 obstacleCount = 0;
    u64 memoryBytes = 0;     // 레이어 데이터 (공유 청크 포함 — Snapshot 이 따로 붙잡은 복제본은 제외)
    u64 publishCount = 0;    // snapshot() 이 새 Revision 을 만든 횟수
};

class NavWorld {
public:
    explicit NavWorld(const WorldDesc& desc = {});
    NavWorld(const NavWorld&) = delete;
    NavWorld& operator=(const NavWorld&) = delete;
    NavWorld(NavWorld&&) noexcept;
    NavWorld& operator=(NavWorld&&) noexcept;
    ~NavWorld();

    [[nodiscard]] UpAxis up() const noexcept;

    // --- 레이어 ---------------------------------------------------------------------------------------
    // desc.up 은 World 의 up 으로 덮어쓴다. 기존 장애물을 새 레이어에도 적용한다.
    [[nodiscard]] Result<LayerHandle> addGridLayer(const GridDesc& desc);
    [[nodiscard]] Result<LayerHandle> addGraphLayer(std::shared_ptr<const Graph> graph);
    Result<void> removeLayer(LayerHandle layer);
    [[nodiscard]] bool hasLayer(LayerHandle layer) const noexcept;
    [[nodiscard]] Result<LayerKind> layerKind(LayerHandle layer) const;
    [[nodiscard]] usize layerCount() const noexcept;
    // 현재 (아직 공개 안 된 편집 포함) 상태 — 읽기 전용. 없거나 종류가 다르면 nullptr
    [[nodiscard]] const GridMap* grid(LayerHandle layer) const noexcept;
    [[nodiscard]] const Graph* graph(LayerHandle layer) const noexcept;

    // --- Grid 편집 ------------------------------------------------------------------------------------
    Result<void> setCell(LayerHandle layer, i32 x, i32 y, u8 cost, AreaId area);
    Result<void> setCellCost(LayerHandle layer, i32 x, i32 y, u8 cost);
    // 경계로 잘라 채우고 바뀐 셀 수를 돌려준다
    Result<u32> fillRect(LayerHandle layer, i32 x0, i32 y0, i32 w, i32 h, u8 cost, AreaId area);

    // --- Graph 편집 -----------------------------------------------------------------------------------
    Result<void> setNodeEnabled(LayerHandle layer, NodeId node, bool enabled);

    // --- 장애물 ---------------------------------------------------------------------------------------
    [[nodiscard]] Result<ObstacleHandle> addObstacle(const ObstacleDesc& desc);
    Result<void> updateObstacle(ObstacleHandle h, const ObstacleDesc& desc); // 이동 · 크기 · 모양 변경
    Result<void> moveObstacle(ObstacleHandle h, Vec3 center);
    Result<void> removeObstacle(ObstacleHandle h);
    [[nodiscard]] const ObstacleDesc* obstacle(ObstacleHandle h) const noexcept;
    [[nodiscard]] usize obstacleCount() const noexcept;
    // 장애물이 막은 셀 · 노드 수 (모든 레이어 합)
    [[nodiscard]] usize obstacleCoverage(ObstacleHandle h) const noexcept;

    // --- 공개 · 변경 추적 -----------------------------------------------------------------------------
    [[nodiscard]] bool hasPendingChanges() const noexcept;
    [[nodiscard]] Revision revision() const noexcept; // 마지막으로 공개한 Revision
    // 바뀐 것이 있으면 다음 Revision 으로 공개하고, 없으면 마지막 Snapshot 을 그대로 돌려준다
    [[nodiscard]] std::shared_ptr<const WorldSnapshot> snapshot();
    // since 이후 (공개된 Revision 까지) 바뀐 영역을 out 에 덧붙인다. 기록이 없을 만큼 오래되었으면 false
    // (호출자는 "모든 곳이 바뀜" 으로 취급한다).
    [[nodiscard]] bool changesSince(Revision since, std::vector<Aabb>& out) const;

    [[nodiscard]] WorldStats stats() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace navoryta
