#pragma once
// 2D 정사각 Navigation Grid (Grid 모듈).
//
//   auto grid = GridMap::create({.width = 256, .height = 256, .cellSize = 1.f});
//   grid->setCost(10, 4, 0);          // 0 = 통행 불가 (벽)
//   grid->setCell(11, 4, 3, 2);       // 비용 배율 3, Area 2 (예: 늪)
//   GridMap snapshot = *grid;         // O(청크 수) — 64×64 청크 포인터만 복사 (Copy-on-Write)
//
// 셀 데이터 (청크 SoA, 64×64 = 4096 셀, 청크당 20 KiB)
//   cost        u8   정적 이동 비용 배율. 0 = 통행 불가, 1..255
//   area        u8   Area (0..63)
//   block       u16  동적 차단 카운트 — 장애물이 겹칠 때마다 1 (World 가 관리)
//   effective   u8   탐색 루프가 읽는 값 = block > 0 ? 0 : cost
//
// 좌표: 셀 (x, y) 의 영역은 평면 좌표 [origin + x·cellSize, origin + (x+1)·cellSize) — UpAxis 로 평면을 고른다
// (core/Types.hpp). 셀 번호(NodeId) = y · width + x.
//
// 스레드 안전: 값 타입. 서로 다른 복사본은 다른 스레드에서 써도 된다 (공유 청크는 쓰기 전에 복제).

#include <array>
#include <memory>
#include <vector>

#include <navoryta/geometry/Aabb.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

struct GridDesc {
    u32 width = 0;
    u32 height = 0;
    f32 cellSize = 1.f;
    Vec3 origin{};           // 셀 (0, 0) 의 최소 모서리
    UpAxis up = UpAxis::Y;
    u8 defaultCost = 1;      // 0 이면 모두 막힌 상태로 시작
    AreaId defaultArea = 0;
};

struct CellCoord {
    i32 x = 0;
    i32 y = 0;
    friend constexpr bool operator==(const CellCoord&, const CellCoord&) noexcept = default;
};

class GridMap {
public:
    static constexpr u32 kChunkBits = 6;
    static constexpr u32 kChunkDim = 1u << kChunkBits; // 64
    static constexpr u32 kChunkCells = kChunkDim * kChunkDim;
    static constexpr u32 kMaxCells = 0xFFFF'FFFEu;

    // InvalidArgument: 크기 0 · 셀 크기가 양의 유한수가 아님 · 원점이 유한하지 않음 · Area > 63
    // OutOfRange: width × height > kMaxCells
    [[nodiscard]] static Result<GridMap> create(const GridDesc& desc);

    GridMap() = default;

    [[nodiscard]] u32 width() const noexcept { return m_width; }
    [[nodiscard]] u32 height() const noexcept { return m_height; }
    [[nodiscard]] u32 cellCount() const noexcept { return m_width * m_height; }
    [[nodiscard]] f32 cellSize() const noexcept { return m_cellSize; }
    [[nodiscard]] Vec3 origin() const noexcept { return m_origin; }
    [[nodiscard]] UpAxis up() const noexcept { return m_up; }

    [[nodiscard]] bool inBounds(i32 x, i32 y) const noexcept {
        return x >= 0 && y >= 0 && static_cast<u32>(x) < m_width && static_cast<u32>(y) < m_height;
    }
    [[nodiscard]] NodeId nodeOf(i32 x, i32 y) const noexcept {
        return static_cast<NodeId>(y) * m_width + static_cast<NodeId>(x);
    }
    [[nodiscard]] CellCoord coordOf(NodeId n) const noexcept {
        return CellCoord{static_cast<i32>(n % m_width), static_cast<i32>(n / m_width)};
    }

    // 범위 밖이면 0 / 통행 불가
    [[nodiscard]] u8 effectiveCost(i32 x, i32 y) const noexcept {
        if (!inBounds(x, y)) {
            return 0;
        }
        const Chunk& c = chunkAt(x, y);
        return c.effective[local(x, y)];
    }
    // 범위 검사 없이 (탐색 루프 · 호출자가 inBounds 를 확인했을 때)
    [[nodiscard]] u8 effectiveCostUnchecked(u32 x, u32 y) const noexcept {
        const Chunk& c = *m_chunks[(y >> kChunkBits) * m_chunksX + (x >> kChunkBits)];
        return c.effective[((y & (kChunkDim - 1)) << kChunkBits) | (x & (kChunkDim - 1))];
    }
    [[nodiscard]] AreaId areaUnchecked(u32 x, u32 y) const noexcept {
        const Chunk& c = *m_chunks[(y >> kChunkBits) * m_chunksX + (x >> kChunkBits)];
        return c.area[((y & (kChunkDim - 1)) << kChunkBits) | (x & (kChunkDim - 1))];
    }
    [[nodiscard]] u8 cost(i32 x, i32 y) const noexcept;
    [[nodiscard]] AreaId area(i32 x, i32 y) const noexcept;
    [[nodiscard]] u16 blockCount(i32 x, i32 y) const noexcept;
    [[nodiscard]] bool walkable(i32 x, i32 y) const noexcept { return effectiveCost(x, y) != 0; }
    // 필터까지 적용한 통행 가능 여부
    [[nodiscard]] bool passable(i32 x, i32 y, const QueryFilter& filter) const noexcept {
        if (!inBounds(x, y)) {
            return false;
        }
        const u32 ux = static_cast<u32>(x);
        const u32 uy = static_cast<u32>(y);
        return effectiveCostUnchecked(ux, uy) != 0 && filter.allows(areaUnchecked(ux, uy));
    }

    // 범위 밖이면 false. area > 63 이면 false.
    bool setCost(i32 x, i32 y, u8 cost);
    bool setArea(i32 x, i32 y, AreaId area);
    bool setCell(i32 x, i32 y, u8 cost, AreaId area);
    bool setWalkable(i32 x, i32 y, bool walkable) { return setCost(x, y, walkable ? u8{1} : u8{0}); }
    // [x0, x0+w) × [y0, y0+h) 를 경계에 맞춰 자른 뒤 채운다. 바뀐 셀 수를 돌려준다.
    u32 fillRect(i32 x0, i32 y0, i32 w, i32 h, u8 cost, AreaId area);
    // 동적 차단 카운트 (World 의 장애물 적용용). 범위 밖은 무시. 포화(65535)되면 false.
    bool addBlock(i32 x, i32 y);
    bool removeBlock(i32 x, i32 y);

    // 좌표 변환
    [[nodiscard]] CellCoord cellOf(Vec3 world) const noexcept;
    [[nodiscard]] Vec3 cellCenter(i32 x, i32 y) const noexcept;
    [[nodiscard]] Aabb cellBounds(i32 x, i32 y) const noexcept; // 높이 방향 두께 0
    [[nodiscard]] Aabb bounds() const noexcept;
    [[nodiscard]] f32 planeHeight() const noexcept { return heightOf(m_origin, m_up); }

    // 통행 가능한 정적 비용의 최솟값 (휴리스틱 배율). 통행 가능 셀이 없으면 0. O(1) — 비용 히스토그램을 유지한다.
    [[nodiscard]] u8 minWalkableCost() const noexcept;
    [[nodiscard]] u32 walkableStaticCellCount() const noexcept;

    [[nodiscard]] usize chunkCount() const noexcept { return m_chunks.size(); }
    [[nodiscard]] bool sharesChunkWith(const GridMap& o, usize chunk) const noexcept {
        return chunk < m_chunks.size() && chunk < o.m_chunks.size() && m_chunks[chunk] == o.m_chunks[chunk];
    }
    [[nodiscard]] usize memoryBytes() const noexcept { return m_chunks.size() * sizeof(Chunk); }

private:
    struct Chunk {
        std::array<u8, kChunkCells> effective;
        std::array<u8, kChunkCells> cost;
        std::array<u8, kChunkCells> area;
        std::array<u16, kChunkCells> block;
    };
    [[nodiscard]] static u32 local(i32 x, i32 y) noexcept {
        return ((static_cast<u32>(y) & (kChunkDim - 1)) << kChunkBits) | (static_cast<u32>(x) & (kChunkDim - 1));
    }
    [[nodiscard]] const Chunk& chunkAt(i32 x, i32 y) const noexcept {
        return *m_chunks[(static_cast<u32>(y) >> kChunkBits) * m_chunksX + (static_cast<u32>(x) >> kChunkBits)];
    }
    Chunk& writableChunk(i32 x, i32 y);

    std::vector<std::shared_ptr<Chunk>> m_chunks;
    std::array<u32, 256> m_costHistogram{}; // 정적 비용별 셀 수 (청크 패딩 셀 제외)
    u32 m_width = 0;
    u32 m_height = 0;
    u32 m_chunksX = 0;
    f32 m_cellSize = 1.f;
    Vec3 m_origin{};
    UpAxis m_up = UpAxis::Y;
};

} // namespace navoryta
