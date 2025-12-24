## Тема

Counting Semaphore, Binary Semaphore, Mutex у FreeRTOS.

## Мета

Ознайомитися з механізмами семафорів і м`ютексів у FreeRTOS: зрозуміти їх призначення, різницю між ними, навчитись застосовувати для синхронізації задач і доступу до спільних ресурсів.

## Опис

Розробити програму, що демонструє обмежує кількість місць у паркінгу, тобто не більше 3 авто можуть заїхати одночасно. Використати при цьому синхронізацію типу Counting Semaphore.
Деталі реалізації:
- 5 задач “автомобілі”;
- кожна бере слот (Take), “паркується” 1 с, потім звільняє (Give);
- решта чекають.

## Результат
~~~
=== Parking simulation started ===
Slots: 3 | Cars: 5 | Parking time: 1000 ms

I (275) main_task: Returned from app_main()
[   553 ms] Car 1 arrived, trying to park...
[   553 ms]     Car 1 PARKED
[   553 ms] Car 2 arrived, trying to park...
[   553 ms]     Car 2 PARKED
[   553 ms] Car 3 arrived, trying to park...
[   559 ms]     Car 3 PARKED
[   554 ms] Car 5 arrived, trying to park...
[   565 ms] >>> Car 5 WAITING — parking full
[   553 ms] Car 4 arrived, trying to park...
[   573 ms] >>> Car 4 WAITING — parking full
[  1553 ms]     Car 1 LEFT (parked 1000 ms)
[  1553 ms]     Car 5 PARKED
[  1555 ms]     Car 2 LEFT (parked 1002 ms)
[  1555 ms]     Car 4 PARKED
[  1561 ms]     Car 3 LEFT (parked 1002 ms)
[  2553 ms]     Car 5 LEFT (parked 1000 ms)
[  2555 ms]     Car 4 LEFT (parked 1000 ms)
[  4296 ms] Car 1 arrived, trying to park...
[  4296 ms]     Car 1 PARKED
[  4298 ms] Car 2 arrived, trying to park...
[  4298 ms]     Car 2 PARKED
[  4304 ms] Car 3 arrived, trying to park...
[  4304 ms]     Car 3 PARKED
~~~
