CC      = gcc
CFLAGS  = -Wall -Wextra -g
PREFIX  = /usr/local

# ── Единственное место где задаётся версия ──────────────────
VERSION = 1.0.0
# ────────────────────────────────────────────────────────────

CFLAGS += -DBC_VERSION=\"$(VERSION)\"

all: bool_calc test_bool_calc

bool_calc: bool_calc.c bool_calc_lib.c bool_calc_lib.h
	$(CC) $(CFLAGS) -o $@ bool_calc.c bool_calc_lib.c

test_bool_calc: test_bool_calc.c bool_calc_lib.c bool_calc_lib.h
	$(CC) $(CFLAGS) -o $@ test_bool_calc.c bool_calc_lib.c

test: test_bool_calc
	./test_bool_calc

asan: CFLAGS += -fsanitize=address,undefined
asan: all

valgrind: test_bool_calc
	valgrind --leak-check=full --error-exitcode=1 ./test_bool_calc

# Doxygen: подставляем VERSION из Makefile
docs: bool_calc_lib.h Doxyfile
	sed "s/^PROJECT_NUMBER.*/PROJECT_NUMBER = $(VERSION)/" Doxyfile | doxygen -

# Просмотр man-страницы без установки
man:
	man ./bool_calc.1

# Установка бинарника и man-страницы
install: bool_calc
	install -d $(PREFIX)/bin $(PREFIX)/share/man/man1
	install -m 755 bool_calc $(PREFIX)/bin/bool_calc
	install -m 644 bool_calc.1 $(PREFIX)/share/man/man1/bool_calc.1

uninstall:
	rm -f $(PREFIX)/bin/bool_calc
	rm -f $(PREFIX)/share/man/man1/bool_calc.1

# Показать текущую версию
version:
	@echo $(VERSION)

clean:
	rm -f bool_calc test_bool_calc *.o
	rm -rf docs/html

.PHONY: all test asan valgrind docs man install uninstall version clean
