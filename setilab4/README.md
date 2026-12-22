# Змейка по сети — lab4 на C++17 (протокол v2)

Реализация задания `04_snakes_task`: UDP, multicast-обнаружение, сервер курса `snakes.ippolitov.me:9193`,
надёжная доставка, смена MASTER, интерфейс в терминале (ncurses). Внешней protobuf-библиотеки не нужно:
формат из `proto/snakes.proto` реализован вручную (`src/proto`).

## Сборка и запуск
Нужны: g++ (C++17), CMake ≥ 3.16, libncursesw-dev.

    cmake -S . -B build && cmake --build build -j
    ./build/snakes --name=Маша        # (необязательно) --server=host:port для отладки
    ./build/snakes_tests              # или: ctest --test-dir build

## Управление
Лобби: ↑/↓ выбор · P/Enter играть · V смотреть · C создать игру · S создать игру на сервере курса · Q выход.
Игра: WASD/стрелки (и ЦФЫВ) · **V** — смотреть / вернуться в игру · **L** — выйти из игры (это разные действия) ·
R — пригласить робота сервера курса (только MASTER).

## Архитектура (слои и ООП)
| Слой | Классы | Ответственность |
| --- | --- | --- |
| `core` | `Endpoint`, `GameConfig`, `IClock/SteadyClock/ManualClock`, `IRandom` | значения и абстракции времени/случайности |
| `proto` | `wire::Writer/Reader`, DTO, `Codec` | кодирование/разбор protobuf, проверка полей, лимит 1200 байт |
| `model` | `Field`, `Snake`, `GameModel`, `StateMapper` | правила игры (тор, спавн 5×5, еда, столкновения, очки) без сети; адаптер модель↔DTO |
| `net` | `ITransport`, `UdpTransport`, `ReliableMessenger`, `HostResolver` | сокеты, ACK/повторы 100 мс, окно дедупликации 1024, Ping, тайм-аут 1000 мс |
| `discovery` | `GameCatalog`, `DiscoveryService` | единый список игр (LAN + сервер), запись живёт 3000 мс |
| `session` | `ISessionController` → `JoiningController`, `ReplicaController` (NORMAL/DEPUTY), `MasterController`; `GameNode` | паттерн «Состояние»: роль узла = контроллер; `GameNode` — фасад для UI |
| `ui` | `Screen` → `LobbyScreen`, `Form`, `GameScreen`, `ConnectingScreen`; `TuiApp` | интерфейс, главный цикл |

Принципы: инкапсуляция (модель не знает о сети), полиморфизм (контроллеры ролей, `ITransport`, `IClock`),
внедрение зависимостей (`SessionServices`), единственная ответственность на класс; тесты подменяют сеть и часы.

## Соответствие заданию (кратко)
* Потоков всего 2 (главный + один резолвер DNS), число не зависит от игроков/игр/смен MASTER; интерфейс не блокируется (poll 20 мс).
* Два сокета (приём multicast / всё остальное), группа 239.192.0.4:9193 на всех multicast-интерфейсах, анонс через каждый.
* Каталог: одна запись на (game_name, endpoint MASTER); Discover серверу раз в 1 с; сбой источника не мешает другому.
* Join/Error/ACK, дедупликация, повтор тем же `msg_seq`, Steer/Status с проверкой порядка, State только с большим `state_order`.
* Failover: NORMAL → DEPUTY, DEPUTY → MASTER (NodeRoleChange + State), перенос неподтверждённых запросов, добровольный выход MASTER (State → ACK → NodeRoleChange → ACK).
* Подключение без конфига (создание игры на сервере): Join каждые 100 мс, Discover каждые 500 мс, срок 5 с, буфер State.
* Проверка размера State ≤ 1145 байт — тест `codec_max_state_is_1145_bytes`.

## Тесты
Симулятор сети с потерями, дублями и перестановками на ручных часах: присоединение, смена статуса, выход,
отказ при 6 участниках, отказ MASTER (failover), добровольный выход MASTER, дубли Join, окно дедупликации.
