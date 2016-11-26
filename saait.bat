@echo off
setlocal enabledelayedexpansion
for /F "usebackq" %%f in (`dir /O-N /b pages\*.cfg`) do set FILES=!FILES! pages/%%f
saait %FILES%
