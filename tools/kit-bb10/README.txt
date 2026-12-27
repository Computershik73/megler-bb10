Megler for BlackBerry 10, @VERSION@ (a test build)
==================================================

Megler runs Android apps on BlackBerry 10 without BlackBerry's own Android runtime (which stops at Android 4.3): each APK becomes
an app of its own on the home screen. Free software, GPL-3.0; its source: @SOURCE@

What it needs
  - A BlackBerry 10 phone ROOTED with AutoRoot (10.3.3.3216 is what this was tried on). Without root the phone refuses this package:
    it is not signed, for BlackBerry's signing servers are gone. By USB it needs BlackBerry's driver on the PC (BlackBerry Link has it);
    by Wi-Fi nothing.
  - 1.5 GB of free space. 2 GB of memory; on a phone with less, big apps will not run.
  - A Windows 10 or 11 PC with OpenSSH, and your phone's root key (AutoRoot's file id_rsa4x). The key is not in this kit.
    The scripts keep a copy of it in %LOCALAPPDATA%\megler-bb10, which only you can read, for Windows' ssh takes no other.
Tried on ONE model alone, a Leap (STR100-2). Z10, Q10, Q5, Z30, Passport, Classic: nobody has yet. Your 3-logs.cmd is what helps most.
You do this at your own risk. The kit writes to Megler's own folders and installs one app; it changes no setting of the phone.

How
  1-check.cmd    finds the phone (USB, or Wi-Fi by its address) and says what it is. Put your id_rsa4x beside it, or drag it in when asked.
  2-install.cmd  installs Megler and puts the APKs of the folder apks into its inbox. Then open Megler on the phone. BlackBerry
                 asks what Megler may do: allow all of it (it keeps your apps in the shared files). Its first start unpacks Android's
                 files, some minutes; every app after that is compiled in the background, a minute or so each, while no app is open.
  3-logs.cmd     collects Megler's logs into a zip. E-mail addresses are taken out; the names of your apps are not. Look before you share it.
Your own APK, XAPK, APKS and APKM files: into the folder apks before 2-install.cmd, or on the phone, Megler > Install APK.

Google Play is not in the kit: its packages are Google's. Apps that need no Google services run without it. (The kit does hold code compiled
ahead of time from Google Play services 26.41.31: of use only if you install that version yourself.)
LICENSE is Megler's own licence; THIRD-PARTY.md and the folder licenses, those of what it is made with.
To take it away: remove Megler's apps and Megler from the home screen, then the folder misc/megler of the phone's files.


Megler для BlackBerry 10, @VERSION@ (тестовая сборка)
=====================================================

Megler запускает приложения Android на BlackBerry 10 без встроенной Android-прослойки (она остановилась на Android 4.3): каждый APK
становится отдельным приложением на домашнем экране. Свободная программа, GPL-3.0; исходный код: @SOURCE@

Что нужно
  - Телефон BlackBerry 10 с ROOT от AutoRoot (проверено на 10.3.3.3216). Без root телефон откажется: пакет не подписан, серверов
    подписи BlackBerry больше нет. По USB нужен драйвер BlackBerry на ПК (он есть в BlackBerry Link), по Wi-Fi ничего не нужно.
  - 1,5 ГБ свободного места. 2 ГБ памяти; если меньше, большие приложения не пойдут.
  - ПК с Windows 10 или 11 и OpenSSH и ключ root вашего телефона (файл id_rsa4x из AutoRoot). В наборе ключа нет.
    Скрипты держат его копию в %LOCALAPPDATA%\megler-bb10, читать её можете только вы: иначе ssh в Windows ключ не примет.
Проверено ТОЛЬКО на одной модели, Leap (STR100-2). На Z10, Q10, Q5, Z30, Passport и Classic ещё никто не пробовал. Больше всего поможет
ваш 3-logs.cmd. Всё это на ваш риск. Набор пишет в папки Megler и ставит одно приложение; настройки телефона он не меняет.

Порядок
  1-check.cmd    находит телефон (USB или адрес в Wi-Fi) и говорит, что это за телефон. Положите id_rsa4x рядом или перетащите, когда спросит.
  2-install.cmd  ставит Megler и кладёт APK из папки apks в его «входящие». Затем откройте Megler на телефоне. BlackBerry
                 спросит, что ему можно: разрешите всё (приложения он хранит в общих файлах). При первом запуске он несколько минут
                 распаковывает файлы Android; потом каждое приложение компилируется в фоне, около минуты, пока другие закрыты.
  3-logs.cmd     собирает журналы Megler в zip. Адреса почты убраны, имена приложений остаются. Посмотрите, прежде чем отправлять.
Свои APK, XAPK, APKS и APKM: в папку apks до 2-install.cmd или на телефоне, Megler > «Установить APK».

Google Play в наборе нет: его пакеты принадлежат Google. Приложения, которым не нужны сервисы Google, работают без него. (В наборе есть код,
заранее скомпилированный из Google Play services 26.41.31: он нужен, только если вы сами поставите эту версию.)
LICENSE: лицензия самого Megler; THIRD-PARTY.md и папка licenses: лицензии того, из чего он сделан.
Удалить: приложения Megler и сам Megler с домашнего экрана, затем папка misc/megler в файлах телефона.
