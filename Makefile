CC = gcc
CFLAGS = -Wall -Wextra -Werror -std=c11 -D_POSIX_C_SOURCE=200809L -O2 -g -MMD -MP -iquote include
LDFLAGS = -pthread -lm

BUILD_DIR = build

SERVER_SRCS = \
	server/main.c \
	server/server.c \
	server/client.c \
	server/protocol.c \
	server/queue.c \
	server/worker.c \
	server/logger.c \
	server/monitor.c \
	server/scheduler.c \
	server/fcfs.c \
	server/round_robin.c \
	server/rate_limiter.c \
	server/oracle.c \
	server/ai_fair.c \
	server/features.c \
	server/ai_predictor.c \
	server/metrics.c \
	server/admin.c

SERVER_OBJS = $(patsubst server/%.c,$(BUILD_DIR)/server_%.o,$(SERVER_SRCS))

CLIENT_SRCS = client/cli_client.c
CLIENT_OBJS = $(patsubst client/%.c,$(BUILD_DIR)/client_%.o,$(CLIENT_SRCS))

SCHED_TEST_OBJS = \
	$(BUILD_DIR)/server_queue.o \
	$(BUILD_DIR)/server_scheduler.o \
	$(BUILD_DIR)/server_fcfs.o \
	$(BUILD_DIR)/server_round_robin.o \
	$(BUILD_DIR)/server_rate_limiter.o \
	$(BUILD_DIR)/server_oracle.o \
	$(BUILD_DIR)/server_ai_fair.o \
	$(BUILD_DIR)/server_protocol.o

AI_TEST_OBJS = \
	$(BUILD_DIR)/server_features.o \
	$(BUILD_DIR)/server_ai_predictor.o \
	$(BUILD_DIR)/server_ai_fair.o

SERVER_BIN = $(BUILD_DIR)/linkit_server
CLIENT_BIN = $(BUILD_DIR)/linkit_client
TEST_PROTOCOL_BIN = $(BUILD_DIR)/test_protocol
TEST_QUEUE_BIN = $(BUILD_DIR)/test_queue
TEST_SCHEDULER_BIN = $(BUILD_DIR)/test_scheduler
TEST_WEIGHTED_BIN = $(BUILD_DIR)/test_weighted_scheduler
TEST_RATELIMIT_BIN = $(BUILD_DIR)/test_rate_limiter
TEST_AI_PRED_BIN = $(BUILD_DIR)/test_ai_predictor
TEST_COLD_START_BIN = $(BUILD_DIR)/test_cold_start

.PHONY: all clean dirs tests

all: dirs $(SERVER_BIN) $(CLIENT_BIN)

tests: dirs $(TEST_PROTOCOL_BIN) $(TEST_QUEUE_BIN) $(TEST_SCHEDULER_BIN) $(TEST_WEIGHTED_BIN) $(TEST_RATELIMIT_BIN) $(TEST_AI_PRED_BIN) $(TEST_COLD_START_BIN)

dirs:
	@mkdir -p $(BUILD_DIR) logs

$(BUILD_DIR)/server_%.o: server/%.c
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/client_%.o: client/%.c
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/test_%.o: tests/%.c
	$(CC) $(CFLAGS) -c $< -o $@

$(SERVER_BIN): $(SERVER_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(CLIENT_BIN): $(CLIENT_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_PROTOCOL_BIN): $(BUILD_DIR)/test_test_protocol.o $(BUILD_DIR)/server_protocol.o $(BUILD_DIR)/server_client.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_QUEUE_BIN): $(BUILD_DIR)/test_test_queue.o $(BUILD_DIR)/server_queue.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_SCHEDULER_BIN): $(BUILD_DIR)/test_test_scheduler.o $(SCHED_TEST_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_WEIGHTED_BIN): $(BUILD_DIR)/test_test_weighted_scheduler.o $(SCHED_TEST_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_RATELIMIT_BIN): $(BUILD_DIR)/test_test_rate_limiter.o $(SCHED_TEST_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_AI_PRED_BIN): $(BUILD_DIR)/test_test_ai_predictor.o $(AI_TEST_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_COLD_START_BIN): $(BUILD_DIR)/test_test_cold_start.o $(AI_TEST_OBJS) $(SCHED_TEST_OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

clean:
	rm -f $(BUILD_DIR)/*.o $(BUILD_DIR)/*.d $(SERVER_BIN) $(CLIENT_BIN) $(TEST_PROTOCOL_BIN) $(TEST_QUEUE_BIN) $(TEST_SCHEDULER_BIN) $(TEST_WEIGHTED_BIN) $(TEST_RATELIMIT_BIN) $(TEST_AI_PRED_BIN) $(TEST_COLD_START_BIN)

-include $(wildcard $(BUILD_DIR)/*.d)
