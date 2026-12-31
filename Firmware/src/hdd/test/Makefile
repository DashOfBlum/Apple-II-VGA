# Host build of the HDD firmware code for test_hdd.py
SRC   := ../..
CFLAGS := -O1 -g -fPIC -Wall -Wextra -Wno-unused-parameter \
          -DFUNCTION_HDD=1 -DANALOG_BRIEL=1 -DCONFIG_SYSCLOCK=126 \
          -Ishim -I$(SRC) -I$(SRC)/hdd/fatfs

OBJS := host.c $(SRC)/hdd/hdd.c $(SRC)/hdd/modeswitch.c $(SRC)/hdd/diskio.c \
        $(SRC)/hdd/fatfs/ff.c $(SRC)/hdd/fatfs/ffunicode.c

libhddhost.so: $(OBJS) $(wildcard $(SRC)/hdd/*.h) Makefile
	$(CC) $(CFLAGS) -shared -o $@ $(OBJS) -lm

clean:
	rm -f libhddhost.so
