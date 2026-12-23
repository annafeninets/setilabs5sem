# Змейка по сети — lab4 (C++17, протокол v2)

Реализация задания `04_snakes_task`: UDP, multicast-обнаружение, сервер курса
`snakes.ippolitov.me:9193`, надёжная доставка, смена MASTER, терминальный UI.
Protobuf реализован вручную (`src/proto`), внешняя библиотека не нужна.

---

## Сборка

### Linux / WSL / виртуальная машина

```bash
sudo apt-get install -y build-essential cmake libncursesw5-dev   # Debian/Ubuntu
# или: sudo dnf install gcc-c++ cmake ncurses-devel               # Fedora

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/snakes_tests          # все unit/integration-тесты
./build/snakes --name=Маша    # запуск клиента
```

---

## Запуск и проверка работоспособности

### 1. Юнит-тесты (обязательно)

```bash
./build/snakes_tests
# или: ctest --test-dir build --output-on-failure
```

Покрыто: codec (в т.ч. State = 1145 байт), модель (спавн, тор, столкновения),
lossy-сеть, Join/Leave/Status, failover MASTER→DEPUTY, graceful exit MASTER,
дедуп-окно 1024, повтор Join.

### 2. Локальная игра (два+ клиента)

В двух терминалах (одна машина / одна LAN):

```bash
./build/snakes --name=Alice
./build/snakes --name=Bob
```

- В первом: **C** — создать игру.
- Во втором: список обновится (multicast `239.192.0.4:9193`), **P/Enter** — играть.
- Управление: **WASD / стрелки**, **V** — смотреть / вернуться, **L** — выйти.
- Проверьте роли: создатель = MASTER, второй = DEPUTY (видно в боковой панели
  и в **cheater-mod**).

### 3. Сервер курса и веб-наблюдатель

```bash
./build/snakes --name=Тестер
# S — создать игру на сервере курса
# или присоединиться к уже существующей серверной игре из списка
```

Откройте https://snakes.ippolitov.me/ — ваша игра должна появиться, ходы и очки
отражаются в браузере. **R** (только MASTER) — пригласить робота сервера.

Адрес сервера по умолчанию `snakes.ippolitov.me:9193`. Для отладки:

```bash
./build/snakes --name=X --server=host:port
```

### 4. Failover

1. Два клиента в одной игре (MASTER + DEPUTY).
2. Убейте процесс MASTER (`Ctrl+C` / закрыть окно).
3. DEPUTY должен стать MASTER, игра продолжается; роли видны в UI / cheater-mod.

### 5. Cheater-mod

В игре нажмите **`~`** или **F2**:

| Клавиша | Действие |
|--------|----------|
| `~` / F2 | вкл/выкл панель |
| **F**    | (только MASTER) принудительно пополнить еду |
| **T**    | (только MASTER) принудительный ход |

Панель показывает `state_order`, `next_player_id`, id/роль/статус/endpoint
каждого участника — удобно сверять правила ролей со скриншота (один MASTER,
при ≥2 игроках — один DEPUTY, NORMAL не становится MASTER сам).

---

## Управление (кратко)

**Лобби:** ↑/↓ выбор · **P/Enter** играть · **V** смотреть · **C** создать ·
**S** создать на сервере курса · **Q** выход.

**Игра:** WASD/стрелки (и ЦФЫВ) · **V** смотреть/вернуться · **L** выйти ·
**R** робот сервера (MASTER, каждое нажатие = +1) · **`~`/F2** cheater-mod.

---

## Структура репозитория

```
src/
  core/          Types (limits/netcfg/timing), Endpoint, Clock, Random, Utf8
  proto/         Wire + Codec (ручной protobuf v2)
  model/         GameModel, Snake, Field, StateMapper
  net/           UdpTransport, ReliableMessenger, HostResolver
  discovery/     GameCatalog, DiscoveryService
  session/       GameNode, Master/Replica/Joining controllers
  ui/            TuiApp, screens, cheater-mod
tests/           TestKit + симулятор сети с потерями/дублями
proto/snakes.proto
```

---

## Cheater-mod

В игре: `~` / F2

| Клавиша | Действие |
|--------|----------|
| **M** | Стать MASTER из любой роли; все участники остаются в игре (старый MASTER/DEPUTY → NORMAL) |
| **F** | Добавить еду на поле (даже сверх цели) |
| **T** | Принудительный ход |

## Одинаковые имена игр

Игра = имя + endpoint MASTER. В списке рядом с именем показывается адрес MASTER.
Две игры с одним именем у разных ведущих — две разные записи.

## Робот сервера курса (R)

Каждое R шлёт один Announcement на сервер. На практике сервер курса часто
присоединяет только одного робота на игру — это ограничение сервера, не клиента.
