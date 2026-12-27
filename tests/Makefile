CC ?= gcc
CFLAGS ?= -std=gnu11 -Wall -Wextra -Werror -g
WIIMOTE := ../external/wiimote-anything
INCLUDES := -I../main -I$(WIIMOTE)/include -I$(WIIMOTE)/src \
	-I../external/bluepad32/src/components/bluepad32/include
SRCS := test_input_map.c ../main/input_map.c ../main/button_map.c ../main/profile.c ../main/adapter_status.c \
	../main/light_color.c \
	$(WIIMOTE)/src/wiimote_crypto.c $(WIIMOTE)/src/wiimote_ext.c $(WIIMOTE)/src/wiimote_proto.c

.PHONY: test clean

test: test_input_map test_gamepad_search test_log_ring test_announcer
	./test_input_map
	./test_gamepad_search
	./test_log_ring
	./test_announcer

test_input_map: $(SRCS) ../main/input_map.h ../main/button_map.h ../main/profile.h ../main/light_color.h
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $(SRCS) -lm

test_gamepad_search: test_gamepad_search.c ../main/gamepad_search.c ../main/gamepad_search.h
	$(CC) $(CFLAGS) -I../main -o $@ test_gamepad_search.c ../main/gamepad_search.c

test_log_ring: test_log_ring.c ../main/log_ring.c ../main/session_log.h
	$(CC) $(CFLAGS) -I../main -o $@ test_log_ring.c ../main/log_ring.c

test_announcer: test_announcer.c ../main/announcer.c ../main/announcer.h
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ test_announcer.c ../main/announcer.c

clean:
	rm -f test_input_map test_gamepad_search test_log_ring test_announcer
