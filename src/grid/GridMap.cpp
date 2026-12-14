#include <navoryta/grid/GridMap.hpp>

#include <algorithm>
#include <cmath>
#include <new>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

Result<GridMap> GridMap::create(const GridDesc& desc) {
    if (desc.width == 0 || desc.height == 0) {
        return makeError(ErrorCode::InvalidArgument, "grid width and height must be > 0");
    }
    if (static_cast<u64>(desc.width) * desc.height > kMaxCells) {
        return makeError(ErrorCode::OutOfRange, "grid has too many cells");
    }
    if (!(desc.cellSize > 0.f) || !std::isfinite(desc.cellSize)) {
        return makeError(ErrorCode::InvalidArgument, "grid cellSize must be a positive finite number");
    }
    if (!isFinite(desc.origin)) {
        return makeError(ErrorCode::InvalidArgument, "grid origin must be finite");
    }
    if (desc.defaultArea >= kMaxAreas) {
        return makeError(ErrorCode::InvalidArgument, "grid defaultArea must be < 64");
    }
    GridMap g;
    g.m_width = desc.width;
    g.m_height = desc.height;
    g.m_cellSize = desc.cellSize;
    g.m_origin = desc.origin;
    g.m_up = desc.up;
    g.m_chunksX = (desc.width + kChunkDim - 1) / kChunkDim;
    const u32 chunksY = (desc.height + kChunkDim - 1) / kChunkDim;
    try {
        // 모든 청크가 처음에는 같은 내용이지만 각자 따로 만든다 — 공유하면 첫 쓰기마다 복제가 일어난다.
        // 경계 밖 패딩 셀은 막힌 상태 (effective = 0) 로 둔다.
        g.m_chunks.reserve(static_cast<usize>(g.m_chunksX) * chunksY);
        for (u32 cy = 0; cy < chunksY; ++cy) {
            for (u32 cx = 0; cx < g.m_chunksX; ++cx) {
                auto c = std::make_shared<Chunk>();
                c->block.fill(0);
                for (u32 ly = 0; ly < kChunkDim; ++ly) {
                    for (u32 lx = 0; lx < kChunkDim; ++lx) {
                        const u32 i = (ly << kChunkBits) | lx;
                        const bool inside = cx * kChunkDim + lx < desc.width && cy * kChunkDim + ly < desc.height;
                        c->cost[i] = inside ? desc.defaultCost : u8{0};
                        c->area[i] = inside ? desc.defaultArea : AreaId{0};
                        c->effective[i] = c->cost[i];
                    }
                }
                g.m_chunks.push_back(std::move(c));
            }
        }
    } catch (const std::bad_alloc&) {
        return makeError(ErrorCode::OutOfMemory, "grid: out of memory");
    }
    g.m_costHistogram[desc.defaultCost] = desc.width * desc.height;
    return g;
}

GridMap::Chunk& GridMap::writableChunk(i32 x, i32 y) {
    auto& p = m_chunks[(static_cast<u32>(y) >> kChunkBits) * m_chunksX + (static_cast<u32>(x) >> kChunkBits)];
    if (p.use_count() > 1) {
        p = std::make_shared<Chunk>(*p);
    }
    return *p;
}

u8 GridMap::cost(i32 x, i32 y) const noexcept {
    return inBounds(x, y) ? chunkAt(x, y).cost[local(x, y)] : u8{0};
}
AreaId GridMap::area(i32 x, i32 y) const noexcept {
    return inBounds(x, y) ? chunkAt(x, y).area[local(x, y)] : AreaId{0};
}
u16 GridMap::blockCount(i32 x, i32 y) const noexcept {
    return inBounds(x, y) ? chunkAt(x, y).block[local(x, y)] : u16{0};
}

bool GridMap::setCell(i32 x, i32 y, u8 newCost, AreaId newArea) {
    if (!inBounds(x, y) || newArea >= kMaxAreas) {
        return false;
    }
    const u32 i = local(x, y);
    const Chunk& r = chunkAt(x, y);
    if (r.cost[i] == newCost && r.area[i] == newArea) {
        return true; // 바뀐 것이 없으면 청크를 복제하지 않는다
    }
    Chunk& c = writableChunk(x, y);
    --m_costHistogram[c.cost[i]];
    ++m_costHistogram[newCost];
    c.cost[i] = newCost;
    c.area[i] = newArea;
    c.effective[i] = c.block[i] > 0 ? u8{0} : newCost;
    return true;
}

bool GridMap::setCost(i32 x, i32 y, u8 newCost) {
    return inBounds(x, y) && setCell(x, y, newCost, area(x, y));
}

bool GridMap::setArea(i32 x, i32 y, AreaId newArea) {
    return inBounds(x, y) && setCell(x, y, cost(x, y), newArea);
}

u32 GridMap::fillRect(i32 x0, i32 y0, i32 w, i32 h, u8 newCost, AreaId newArea) {
    if (w <= 0 || h <= 0 || newArea >= kMaxAreas) {
        return 0;
    }
    const i64 xa = std::max<i64>(x0, 0);
    const i64 ya = std::max<i64>(y0, 0);
    const i64 xb = std::min<i64>(static_cast<i64>(x0) + w, m_width);
    const i64 yb = std::min<i64>(static_cast<i64>(y0) + h, m_height);
    u32 changed = 0;
    for (i64 y = ya; y < yb; ++y) {
        for (i64 x = xa; x < xb; ++x) {
            const i32 xi = static_cast<i32>(x);
            const i32 yi = static_cast<i32>(y);
            if (cost(xi, yi) != newCost || area(xi, yi) != newArea) {
                setCell(xi, yi, newCost, newArea);
                ++changed;
            }
        }
    }
    return changed;
}

bool GridMap::addBlock(i32 x, i32 y) {
    if (!inBounds(x, y)) {
        return false;
    }
    const u32 i = local(x, y);
    if (chunkAt(x, y).block[i] == 0xFFFF) {
        return false;
    }
    Chunk& c = writableChunk(x, y);
    ++c.block[i];
    c.effective[i] = 0;
    return true;
}

bool GridMap::removeBlock(i32 x, i32 y) {
    if (!inBounds(x, y)) {
        return false;
    }
    const u32 i = local(x, y);
    if (chunkAt(x, y).block[i] == 0) {
        return false;
    }
    Chunk& c = writableChunk(x, y);
    --c.block[i];
    c.effective[i] = c.block[i] > 0 ? u8{0} : c.cost[i];
    return true;
}

CellCoord GridMap::cellOf(Vec3 world) const noexcept {
    const Vec2 p = toPlane(world, m_up);
    const Vec2 o = toPlane(m_origin, m_up);
    const f32 fx = std::floor((p.x - o.x) / m_cellSize);
    const f32 fy = std::floor((p.y - o.y) / m_cellSize);
    // NaN · 무한 · i32 범위 밖은 확실히 범위 밖인 좌표로
    auto clampI = [](f32 f) -> i32 {
        if (!(f >= -2147483520.f && f <= 2147483520.f)) {
            return f > 0.f ? 0x7FFFFF00 : -0x7FFFFF00;
        }
        return static_cast<i32>(f);
    };
    return CellCoord{clampI(fx), clampI(fy)};
}

Vec3 GridMap::cellCenter(i32 x, i32 y) const noexcept {
    const Vec2 o = toPlane(m_origin, m_up);
    const Vec2 c{o.x + (static_cast<f32>(x) + 0.5f) * m_cellSize, o.y + (static_cast<f32>(y) + 0.5f) * m_cellSize};
    return fromPlane(c, planeHeight(), m_up);
}

Aabb GridMap::cellBounds(i32 x, i32 y) const noexcept {
    const Vec2 o = toPlane(m_origin, m_up);
    const Vec2 lo{o.x + static_cast<f32>(x) * m_cellSize, o.y + static_cast<f32>(y) * m_cellSize};
    const Vec2 hi{lo.x + m_cellSize, lo.y + m_cellSize};
    return Aabb::fromMinMax(fromPlane(lo, planeHeight(), m_up), fromPlane(hi, planeHeight(), m_up));
}

Aabb GridMap::bounds() const noexcept {
    Aabb b = cellBounds(0, 0);
    b.expand(cellBounds(static_cast<i32>(m_width) - 1, static_cast<i32>(m_height) - 1));
    return b;
}

u8 GridMap::minWalkableCost() const noexcept {
    for (u32 c = 1; c < 256; ++c) {
        if (m_costHistogram[c] != 0) {
            return static_cast<u8>(c);
        }
    }
    return 0;
}

u32 GridMap::walkableStaticCellCount() const noexcept {
    return cellCount() - m_costHistogram[0];
}

} // namespace navoryta
