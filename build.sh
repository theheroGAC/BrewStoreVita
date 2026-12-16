#!/bin/sh
cd /d/BrewStoreVita || exit 9
make VITASDK=/c/msys64/usr/local/vitasdk clean > /dev/null 2>&1
mkdir -p build
make VITASDK=/c/msys64/usr/local/vitasdk > build/make.log 2>&1
echo "EXIT=$?" >> build/make.log
