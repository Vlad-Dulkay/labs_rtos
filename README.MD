## Тема

Stream & message buffers, event groups у FreeRTOS.

## Мета

Ознайомитись з механізмом stream buffer для передавання безперервного потоку байтів. Відпрацювати застосування event groups для синхронізації задач та координації подій.

## Опис

Результатом має бути демо-проєкт, у якому:
- Є не менше 3 задач. 

Використовуються: 
- stream buffer для потоку байтів,
- message buffer для окремих повідомлень,
- event group для координації станів/подій (готовність, помилки, тайм-аут тощо).

Сюжет демо-проєкту: 
- Логер подій з буферизацією

Задачі: 
- EventProducerTask (генерує події),
- StreamLoggerTask (збирає raw-лог),
- MsgReporterTask (надсилає зведені записи),
- SupervisorTask.

Stream buffer – для чого:
EventProducerTask кидає короткі “сирі” записи (ідентифікатори, timestamp’и) у stream buffer, StreamLoggerTask зберігає/друкує їх пачками

Message buffer – для чого: 
MsgReporterTask періодично формує “пакет звіту” (рядок з підсумком або struct) і відправляє в message buffer до SupervisorTask

Event group – що сигналізує: 
- Біти“LOG_ACTIVE” (є події у потоці),
- Біти“REPORT_READY” (прийнято новий summary), 
- Біти“LOG_OVERFLOW” (якщо stream buffer часто переповнюється)


## Результат
~~~
Demo started: StreamBuffer/MessageBuffer/EventGroup (overflow demo + bit prints)
I (278) main_task: Returned from app_main()
[    20 ms] EVENT: set BIT_LOG_ACTIVE
[    26 ms] EVENT_GROUP (after set): LOG_ACTIVE=1 REPORT_READY=0 LOG_OVERFLOW=0 (raw=0x01)
[    34 ms] Producer: pushed id=1 (total_produced=1)
[    39 ms] EVENT: set BIT_LOG_ACTIVE
[    42 ms] EVENT_GROUP (after set): LOG_ACTIVE=1 REPORT_READY=0 LOG_OVERFLOW=0 (raw=0x01)
[    50 ms] Producer: pushed id=2 (total_produced=2)
[   140 ms] Logger: RAW id=1 ts=20 type=85
[   140 ms] Logger: RAW id=2 ts=39 type=26
[   140 ms] Logger: processed batch=2 (total_logged=2)
[   141 ms] EVENT: set BIT_LOG_ACTIVE
[   144 ms] EVENT_GROUP (after set): LOG_ACTIVE=1 REPORT_READY=0 LOG_OVERFLOW=0 (raw=0x01)
[   152 ms] Producer: pushed id=3 (total_produced=3)
[   256 ms] EVENT: set BIT_LOG_ACTIVE
[   256 ms] EVENT_GROUP (after set): LOG_ACTIVE=1 REPORT_READY=0 LOG_OVERFLOW=0 (raw=0x01)
[   256 ms] Producer: pushed id=4 (total_produced=4)
[   261 ms] Logger: RAW id=3 ts=141 type=69
[   264 ms] Logger: RAW id=4 ts=256 type=36
[   268 ms] Logger: processed batch=2 (total_logged=4)
[   261 ms] EVENT: set BIT_LOG_ACTIVE
[   277 ms] EVENT_GROUP (after set): LOG_ACTIVE=1 REPORT_READY=0 LOG_OVERFLOW=0 (raw=0x01)
[   285 ms] Producer: pushed id=5 (total_produced=5)
[   393 ms] Logger: RAW id=5 ts=261 type=75
[   393 ms] Logger: processed batch=1 (total_logged=5)
[   393 ms] EVENT: cleared BIT_LOG_ACTIVE
[   394 ms] EVENT_GROUP (after clear): LOG_ACTIVE=0 REPORT_READY=0 LOG_OVERFLOW=0 (raw=0x00)
[   402 ms] Logger: stream buffer EMPTY -> cleared BIT_LOG_ACTIVE
[   399 ms] EVENT: set BIT_LOG_ACTIVE
[   411 ms] EVENT_GROUP (after set): LOG_ACTIVE=1 REPORT_READY=0 LOG_OVERFLOW=0 (raw=0x01)
[   419 ms] Producer: pushed id=6 (total_produced=6)
[   424 ms] EVENT: set BIT_LOG_ACTIVE
[   427 ms] EVENT_GROUP (after set): LOG_ACTIVE=1 REPORT_READY=0 LOG_OVERFLOW=0 (raw=0x01)
[   435 ms] Producer: pushed id=7 (total_produced=7)
[   440 ms] EVENT: set BIT_LOG_ACTIVE
[   443 ms] EVENT_GROUP (after set): LOG_ACTIVE=1 REPORT_READY=0 LOG_OVERFLOW=0 (raw=0x01)
[   452 ms] Producer: pushed id=8 (total_produced=8)
[   528 ms] Logger: RAW id=6 ts=399 type=46
[   528 ms] Logger: RAW id=7 ts=424 type=26
[   528 ms] Logger: RAW id=8 ts=440 type=93
[   528 ms] Logger: processed batch=3 (total_logged=8)
[   533 ms] EVENT: cleared BIT_LOG_ACTIVE
~~~
