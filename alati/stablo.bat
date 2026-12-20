@echo off
rem ===========================================================================================
rem  stablo.bat (K11): pokrece celo stablo iz PODELA_RADA, svaki program u svom prozoru.
rem
rem        Izvor (ID 0)
rem          Koren (ID 1)
rem            Region 1 (ID 2)            <- grupa 1: prva polovina uredjaja (ID 1000-1049)
rem            Region 2 (ID 3)
rem              Podregion (ID 4)         <- grupa 2: ostali uredjaji (ID 1050-1099)
rem
rem  Upotreba:  alati\stablo.bat [FOLDER_SA_EXE]
rem             podrazumevano x64\Debug; npr. alati\stablo.bat x64\Release ili build\mingw
rem
rem  Redosled: Izvor, koren, regioni, podregion, pa uredjaji. Posle svakog programa skripta
rem  ceka da on slusa na svom portu (najvise 10 s) i prekida se ako ne slusa, npr. kada Izvor
rem  nije iz A6 ili je port zauzet. Zatim ceka jos CEKANJE_S sekundi, da se cvor registruje kod
rem  roditelja pre nego sto se deca povezu. Redosled nije obavezan, jer T_roditelj ponavlja
rem  povezivanje svake sekunde, ali uredjaji bez registrovanog stabla dobijaju odbijanje
rem  BEZ_RODITELJA. Pre merenja proveriti u prozoru Izvora da se vide sva cetiri agregatora.
rem
rem  Obe grupe uredjaja su u jednom Potrosacu (--agregator i --agregator2), pa sve niti krecu na
rem  isti dogadjaj (T1). Programi se gase sa q (ili Ctrl+C) u svom prozoru, prvo Potrosac.
rem  Prozori ostaju otvoreni posle izlaza, da bi se video zavrsni izvestaj.
rem ===========================================================================================
setlocal EnableExtensions DisableDelayedExpansion

rem --- Podesavanja (menjati po potrebi) ------------------------------------------------------
set IP=127.0.0.1
set P_IZVOR=6000
set P_KOREN=6001
set P_REGION1=6002
set P_REGION2=6003
set P_PODREGION=6004

rem Snaga u kW. Zbir budzeta dece sme da bude veci od budzeta roditelja.
set UKUPNO=1000
set B_KOREN=600
set B_REGION1=250
set B_REGION2=300
set B_PODREGION=200
set PRAG=30

set UREDJAJA=100
set ZAHTEVA=100
set SNAGA=1-20
set ZADRZAVANJE_MS=100
set CEKANJE_S=2

rem TRAG=1: svaki agregator pri gasenju upisuje trag zahteva (T2) u rezultati\trag_ID.csv
set TRAG=0
rem ------------------------------------------------------------------------------------------

rem Putanje se postavljaju bez zagrada oko vrednosti, jer putanja sme da sadrzi ")".
for %%I in ("%~dp0..") do set "KOREN=%%~fI"
set "BIN=%KOREN%\x64\Debug"
if not "%~1"=="" set "BIN=%~f1"
set "REZ=%KOREN%\rezultati"
if not exist "%REZ%\" mkdir "%REZ%"
if not exist "%REZ%\" goto nema_rez

for %%P in (Izvor Agregator Potrosac) do if not exist "%BIN%\%%P.exe" goto nema_exe

set "TRAG1="
set "TRAG2="
set "TRAG3="
set "TRAG4="
if not "%TRAG%"=="1" goto pokreni
set TRAG1=--trag "%REZ%\trag_1.csv"
set TRAG2=--trag "%REZ%\trag_2.csv"
set TRAG3=--trag "%REZ%\trag_3.csv"
set TRAG4=--trag "%REZ%\trag_4.csv"

:pokreni

echo Izvor na portu %P_IZVOR%, ukupno %UKUPNO% kW
start "Izvor" /D "%REZ%" cmd /k call "%BIN%\Izvor.exe" --port %P_IZVOR% --ukupno %UKUPNO%
call :cekaj_port %P_IZVOR% || goto ne_slusa
call :cekaj

echo Koren (ID 1) na portu %P_KOREN%, budzet %B_KOREN% kW
start "Koren 1" /D "%REZ%" cmd /k call "%BIN%\Agregator.exe" --id 1 --port %P_KOREN% --budzet %B_KOREN% --roditelj %IP%:%P_IZVOR% --prag-viska %PRAG% %TRAG1%
call :cekaj_port %P_KOREN% || goto ne_slusa
call :cekaj

echo Region 1 (ID 2) na portu %P_REGION1% i Region 2 (ID 3) na portu %P_REGION2%
start "Region 1 (2)" /D "%REZ%" cmd /k call "%BIN%\Agregator.exe" --id 2 --port %P_REGION1% --budzet %B_REGION1% --roditelj %IP%:%P_KOREN% --prag-viska %PRAG% %TRAG2%
start "Region 2 (3)" /D "%REZ%" cmd /k call "%BIN%\Agregator.exe" --id 3 --port %P_REGION2% --budzet %B_REGION2% --roditelj %IP%:%P_KOREN% --prag-viska %PRAG% %TRAG3%
call :cekaj_port %P_REGION1% || goto ne_slusa
call :cekaj_port %P_REGION2% || goto ne_slusa
call :cekaj

echo Podregion (ID 4) na portu %P_PODREGION%, ispod Regiona 2
start "Podregion (4)" /D "%REZ%" cmd /k call "%BIN%\Agregator.exe" --id 4 --port %P_PODREGION% --budzet %B_PODREGION% --roditelj %IP%:%P_REGION2% --prag-viska %PRAG% %TRAG4%
call :cekaj_port %P_PODREGION% || goto ne_slusa
call :cekaj

echo Potrosac: %UREDJAJA% uredjaja (prva polovina na Regionu 1, ostali na Podregionu), %ZAHTEVA% zahteva po uredjaju
start "Potrosac" /D "%REZ%" cmd /k call "%BIN%\Potrosac.exe" --agregator %IP%:%P_REGION1% --agregator2 %IP%:%P_PODREGION% --prvi-id 1000 --uredjaja %UREDJAJA% --zahteva %ZAHTEVA% --snaga %SNAGA% --zadrzavanje-ms %ZADRZAVANJE_MS% --csv "%REZ%\potrosac.csv"

echo Pokrenuto. Rezultati: "%REZ%"
endlocal
exit /b 0

:ne_slusa
echo Niko ne slusa na portu %NE_SLUSA% posle 10 s. Proveriti prozor tog programa: port je
echo mozda zauzet, ili Izvor nije iz A6 (Izvor iz M0 samo ispise konfiguraciju i izadje).
echo Pokretanje je prekinuto; vec otvorene prozore zatvoriti sa q.
endlocal
exit /b 1

:nema_rez
echo Folder za rezultate "%REZ%" ne postoji i ne moze da se napravi.
endlocal
exit /b 1

:nema_exe
echo Nema Izvor.exe, Agregator.exe ili Potrosac.exe u "%BIN%".
echo Izgraditi resenje ili zadati folder: alati\stablo.bat FOLDER
endlocal
exit /b 1

rem ping umesto timeout, jer timeout ne radi kada je ulaz preusmeren (npr. iz druge skripte)
:cekaj
set /a PINGOVA=CEKANJE_S+1
ping -n %PINGOVA% 127.0.0.1 >nul
exit /b 0

rem Ceka najvise 10 s da program slusa na portu %1 (red "0.0.0.0:PORT  0.0.0.0:0" u netstat,
rem bez oslanjanja na naziv stanja, koji Windows prevodi). Vraca 1 ako ne slusa.
:cekaj_port
set "NE_SLUSA=%1"
for /L %%N in (1,1,10) do (
    netstat -an -p TCP | findstr /R /C:"0\.0\.0\.0:%1  *0\.0\.0\.0:0" >nul && exit /b 0
    ping -n 2 127.0.0.1 >nul
)
exit /b 1
