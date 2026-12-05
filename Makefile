# Makefile for Morpher. Run "make" in this folder (w64devkit includes make).
#
# make only rebuilds what changed: edit morph.c and only morph.o is
# recompiled before relinking. Edit image.h and everything that
# includes it gets rebuilt.

CC     = gcc
CFLAGS = -O2 -Wall -Wextra
LIBS   = -mwindows -lgdiplus -lcomdlg32 -lcomctl32 -lgdi32 -luser32
OBJS   = main.o image.o morph.o

morpher.exe: $(OBJS)
	$(CC) $(OBJS) -o $@ $(LIBS)

# Which headers each object depends on. make already knows how to turn
# a .c into a .o (it runs: $(CC) $(CFLAGS) -c file.c -o file.o)
main.o:  main.c image.h morph.h
image.o: image.c image.h
morph.o: morph.c morph.h image.h

clean:
	rm -f $(OBJS) morpher.exe
