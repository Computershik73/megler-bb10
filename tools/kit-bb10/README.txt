Megler for BlackBerry 10, @VERSION@ (a test build)
==================================================

Megler runs Android apps on BlackBerry 10 without BlackBerry's own Android runtime (which stops at Android 4.3): each APK becomes
an app of its own on the home screen. Free software, GPL-3.0; its source: @SOURCE@

What it needs
  - A BlackBerry 10 phone ROOTED with AutoRoot (10.3.3.3216 is what this was tried on), its options use.root and use.sshd on;
    use.berrycore is not needed. Without root the phone refuses this package: it is not signed, for BlackBerry's signing servers are gone. By USB it needs BlackBerry's driver on the PC (BlackBerry Link has it);
    by Wi-Fi nothing.
  - 1.5 GB of free space, 2.5 GB with Google Play. 2 GB of memory; on a phone with less, big apps will not run.
  - A Windows 10 or 11 PC with OpenSSH, and your phone's root key (AutoRoot's file id_rsa4x). The key is not in this kit.
    The scripts keep a copy of it in %LOCALAPPDATA%\megler-bb10, which only you can read, for Windows' ssh takes no other.
Tried on ONE model alone, a Leap (STR100-2). Z10, Q10, Q5, Z30, Passport, Classic: nobody has yet. Your 3-logs.cmd is what helps most.
You do this at your own risk. The kit writes to Megler's own folders and installs one app; it changes no setting of the phone.

How
  1-check.cmd    finds the phone (USB, or Wi-Fi by its address) and says what it is. Put your id_rsa4x beside it, or drag it in when asked.
  2-install.cmd  installs Megler, puts the APKs of the folder apks into its inbox, and Google Play beside them (the folder google).
                 Then open Megler on the phone. BlackBerry asks what Megler may do: allow all of it (it keeps your apps in the shared
                 files). Its first start unpacks Android's files, some minutes, and asks whether you want Google Play; every app after
                 that is compiled in the background, a minute or so each (Play Store some five), while no app is open.
  3-logs.cmd     collects Megler's logs into a zip. E-mail addresses are taken out; the names of your apps are not. Look before you share it.
Your own APK, XAPK, APKS and APKM files: into the folder apks before 2-install.cmd, or on the phone, Megler > Install APK.

Google Play: the folder google has Google Play Store, Google Play services and microG, as Megler for Windows 10 Mobile has them. Megler asks once:
"Install Google Play" puts Google's own on the home screen; open Play Store there, sign in, and install apps from it (it updates itself).
"Use microG" gives your apps microG's services in their place: far less memory, no store. Megler > Settings > Google Services changes it later.
To have neither, delete the folder google before 2-install.cmd. If you put Megler's BAR on the phone in some other way than with this kit,
copy the four files of that folder into misc/megler/bundled of the phone's files and open Megler again.
LICENSE is Megler's own licence; THIRD-PARTY.md and the folder licenses, those of what it is made with. The APKs in the folder google are
Google's and the microG project's, unchanged, and under their terms.
To take it away: remove Megler's apps and Megler from the home screen, then the folder misc/megler of the phone's files.


Megler для BlackBerry 10, @VERSION@ (тестовая сборка)
=====================================================

Megler запускает приложения Android на BlackBerry 10 без встроенной Android-прослойки (она остановилась на Android 4.3): каждый APK
становится отдельным приложением на домашнем экране. Свободная программа, GPL-3.0; исходный код: @SOURCE@

Что нужно
  - Телефон BlackBerry 10 с ROOT от AutoRoot (проверено на 10.3.3.3216) с включёнными use.root и use.sshd; use.berrycore не нужен.
    Без root телефон откажется: пакет не подписан, серверов
    подписи BlackBerry больше нет. По USB нужен драйвер BlackBerry на ПК (он есть в BlackBerry Link), по Wi-Fi ничего не нужно.
  - 1,5 ГБ свободного места, с Google Play 2,5 ГБ. 2 ГБ памяти; если меньше, большие приложения не пойдут.
  - ПК с Windows 10 или 11 и OpenSSH и ключ root вашего телефона (файл id_rsa4x из AutoRoot). В наборе ключа нет.
    Скрипты держат его копию в %LOCALAPPDATA%\megler-bb10, читать её можете только вы: иначе ssh в Windows ключ не примет.
Проверено ТОЛЬКО на одной модели, Leap (STR100-2). На Z10, Q10, Q5, Z30, Passport и Classic ещё никто не пробовал. Больше всего поможет
ваш 3-logs.cmd. Всё это на ваш риск. Набор пишет в папки Megler и ставит одно приложение; настройки телефона он не меняет.

Порядок
  1-check.cmd    находит телефон (USB или адрес в Wi-Fi) и говорит, что это за телефон. Положите id_rsa4x рядом или перетащите, когда спросит.
  2-install.cmd  ставит Megler, кладёт APK из папки apks в его «входящие» и рядом Google Play (папка google). Затем откройте
                 Megler на телефоне. BlackBerry спросит, что ему можно: разрешите всё (приложения он хранит в общих файлах). При
                 первом запуске он несколько минут распаковывает файлы Android и спрашивает, нужен ли Google Play; потом каждое
                 приложение компилируется в фоне, около минуты (Play Store минут пять), пока другие закрыты.
  3-logs.cmd     собирает журналы Megler в zip. Адреса почты убраны, имена приложений остаются. Посмотрите, прежде чем отправлять.
Свои APK, XAPK, APKS и APKM: в папку apks до 2-install.cmd или на телефоне, Megler > «Установить APK».

Google Play: в папке google лежат Google Play Маркет, сервисы Google Play и microG, как в Megler для Windows 10 Mobile. Megler спросит один раз:
«Установить Google Play» ставит настоящие сервисы и магазин на домашний экран; откройте Play Маркет, войдите в аккаунт и ставьте приложения
из него (он обновляется сам). «Использовать microG» даёт приложениям сервисы microG: памяти нужно намного меньше, магазина нет. Поменять
выбор можно потом: Megler > «Настройки» > «Сервисы Google». Не нужно ни то, ни другое: удалите папку google до 2-install.cmd. Если вы ставите
BAR не этим набором, скопируйте четыре файла из этой папки в misc/megler/bundled в файлах телефона и откройте Megler ещё раз.
LICENSE: лицензия самого Megler; THIRD-PARTY.md и папка licenses: лицензии того, из чего он сделан. APK в папке google принадлежат Google и
проекту microG, они не изменены и распространяются на их условиях.
Удалить: приложения Megler и сам Megler с домашнего экрана, затем папка misc/megler в файлах телефона.
