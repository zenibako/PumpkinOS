include ../common.mak

PROGRAM=$(BIN)/libmain$(SOEXT)
SOURCE=main.c
OBJS=$(SOURCE:%.c=%.o)

.PHONY: all clean

all: $(PROGRAM)

$(PROGRAM): $(OBJS)
	@echo Linking libmain$(SOEXT)
	@$(CC) $(SHARED) -o $(PROGRAM) $(OBJS) -L$(BIN) -lpit

clean:
	@rm -f $(PROGRAM) $(OBJS)
