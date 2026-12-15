# 경로 탐색 알고리즘 · 휴리스틱

0.1.0에 구현된 것과 이후 버전 계획, 그리고 각 알고리즘에 맞는 그래프 구조 · 사용 조건입니다.
구현 상태는 [DEVELOPMENT_CHECKLIST.md](../DEVELOPMENT_CHECKLIST.md)가 기준입니다.

## 구현됨 (0.1.0)

| 알고리즘 | 최적 | 적합한 구조 · 조건 | 비고 |
|---|---|---|---|
| A* | 예 (허용 휴리스틱일 때) | Grid · Graph, 비음수 비용 | 기본값 |
| Weighted A* | 비용 ≤ w × 최적 | 큰 열린 지도, 지연이 중요할 때 | `heuristicWeight ≥ 1` |
| Dijkstra | 예 | 휴리스틱을 쓸 수 없는 그래프(텔레포트 · 0 길이 간선), 기준 결과 | `heuristic = Zero`와 같음 |

공통 구현 `searchPath<Domain>()`: 이진 힙(지연 삭제), 세대 번호로 초기화를 생략하는 스레드별 Scratch, 열린 집합 순서 `(f, h, 동점 키)` — 동점 키는 `TieBreak::NodeIndex`(기본, 노드 번호) 또는 `TieBreak::InsertionOrder`(넣은 순서 —
기존 엔진의 A* 결과를 그대로 재현할 때, 부분 경로 후보도 먼저 확장한 쪽 유지). 모드는 컴파일 시점에 갈라져 기본 경로에 비용이 없습니다.
한 노드는 닫힌 뒤 다시 열지 않습니다 — 일관(consistent) 휴리스틱에서만 최적이며, 아래 허용 휴리스틱은 모두 일관입니다.

## 휴리스틱

| 종류 | 공식 (dx, dy[, dz]) | 허용 · 일관 조건 |
|---|---|---|
| Manhattan | \|dx\| + \|dy\| (+ \|dz\|) | 4방향 Grid |
| Octile | max + (√2 − 1) · min | 8방향 Grid |
| Chebyshev | max(\|dx\|, \|dy\|, \|dz\|) | 8방향 Grid (Octile보다 느슨함) |
| Euclidean | √(dx² + dy² + dz²) | 모든 경우 (Graph의 Auto) |
| Zero | 0 | 항상 (= Dijkstra) |
| SquaredEuclidean | dx² + dy² + dz² | **허용 아님** — 우선순위 정책용, 최적 보장 없음 |
| Custom | 사용자 함수 | 사용자 책임 (`heuristicIsAdmissible`이 false) |

**배율(지형 비용 기반)**: 휴리스틱에 "도달 가능한 가장 싼 단위 비용"을 곱합니다.

- Grid: `cellSize × (통행 가능한 셀 비용의 최솟값) × (필터가 허용한 Area 비용의 최솟값)`
  — 셀 비용 히스토그램으로 편집마다 O(1)에 유지합니다.
- Graph: 모든 간선의 `비용 / 직선 거리` 최솟값 × 필터 Area 비용 최솟값. 길이 0인 간선이 있으면 0(= Dijkstra)이 됩니다.

이렇게 하면 비용 배율이 1보다 작은 도로 Area가 있어도 A*가 최적을 유지합니다(`tests/regression`).
허용성은 `tests/unit/test_pathfinding.cpp`가 무작위 Grid · Graph에서 기준 Dijkstra와 비용을 비교해 확인합니다.

## Grid 이동 규칙

- 4방향 비용 1 × 도착 셀 비용, 대각 √2 × 도착 셀 비용(× 셀 크기 × Area 비용).
- 코너 컷 금지(기본): 대각 이동은 양옆 직교 셀이 모두 통행 가능해야 합니다. 허용 시에도 둘 다 막혔으면 금지.
- 직선 검사 · Raycast: Amanatides–Woo 셀 순회. 정확히 격자 꼭짓점을 지날 때는 양옆 셀을 모두 검사합니다.

## 계획 (사용 조건 포함)

| 알고리즘 | 버전 | 적합한 경우 |
|---|---|---|
| BFS · DFS | 0.2.0 | 균일 비용 · 연결성 검사 (BFS는 비가중 최단) |
| Greedy Best-First | 0.2.0 | 최적이 필요 없는 빠른 근사 |
| Bidirectional A* | 0.2.0 | 양방향 간선이 대부분인 큰 Graph |
| IDA* | 0.2.0 | 메모리가 극히 작은 환경 |
| Jump Point Search | 0.2.0 | **균일 비용** 8방향 Grid (비용이 다르면 적용 불가) |
| Theta* · Lazy Theta* | 0.2.0 | Any-angle 경로 (Grid 스무딩의 상위 호환) |
| HPA* | 0.6.0 | 큰 Grid · 반복 질의 (클러스터 사전 계산) |
| D* Lite · LPA* · Incremental | 0.8.0 | 지도가 조금씩 바뀌며 같은 목표를 반복 탐색 |
| ARA* | 0.8.0 | 시간 예산 안에서 점점 좋은 해 |
| Time-expanded | 0.8.0 | 시간에 따라 막히는 간선(문 · 엘리베이터 일정) |
