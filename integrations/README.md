# integrations/

다른 SDK와의 어댑터를 두는 곳입니다. 각 어댑터는 `integrations/<sdk>/`에 두고 Navoryta와 자기 SDK만 포함합니다
(다른 어댑터를 포함하면 `ModuleDependencies` 시험이 실패합니다). 핵심 라이브러리는 이 폴더를 포함하지 않습니다.

0.1.0에는 어댑터가 없습니다. Axiontela는 어댑터가 아니라 핵심 의존성으로 연동되어 있습니다.
SDK별 계획과 상태는 [docs/INTEGRATION.md](../docs/INTEGRATION.md)에 있습니다.
