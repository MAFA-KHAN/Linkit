#include "scheduler.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static Message make_msg(unsigned long long id, int sender_id, const char *sender) {
    Message m;
    memset(&m, 0, sizeof(m));
    m.message_id = id;
    m.sender_id = sender_id;
    snprintf(m.sender, sizeof(m.sender), "%s", sender);
    snprintf(m.recipient, sizeof(m.recipient), "*");
    snprintf(m.content, sizeof(m.content), "msg_%llu", id);
    m.is_public = 1;
    return m;
}

static void test_fcfs_order(void) {
    QueueSystem qs;
    Scheduler sched;
    assert(queue_system_init(&qs, 3, 10, 30) == LINKIT_OK);
    assert(scheduler_init(&sched, 3, POLICY_FCFS, 10, 2) == LINKIT_OK);

    QueueDropReason r = DROP_NONE;
    Message m1 = make_msg(1, 0, "A");
    Message m2 = make_msg(2, 0, "A");
    Message m3 = make_msg(3, 1, "B");
    Message m4 = make_msg(4, 2, "C");

    assert(queue_enqueue(&qs, 0, &m1, &r) == LINKIT_OK);
    assert(queue_enqueue(&qs, 0, &m2, &r) == LINKIT_OK);
    assert(queue_enqueue(&qs, 1, &m3, &r) == LINKIT_OK);
    assert(queue_enqueue(&qs, 2, &m4, &r) == LINKIT_OK);

    unsigned long long expected[4] = {1, 2, 3, 4};
    for (int i = 0; i < 4; i++) {
        Message out;
        assert(scheduler_pop_next(&sched, &qs, &out) == LINKIT_OK);
        assert(out.message_id == expected[i]);
    }

    scheduler_destroy(&sched);
    queue_system_destroy(&qs);
    printf("[PASS] test_fcfs_order\n");
}

static void test_round_robin_order(void) {
    QueueSystem qs;
    Scheduler sched;
    assert(queue_system_init(&qs, 3, 10, 30) == LINKIT_OK);
    assert(scheduler_init(&sched, 3, POLICY_RR, 10, 2) == LINKIT_OK);

    QueueDropReason r = DROP_NONE;
    /* Client 0 has 3 messages, Client 2 has 2 messages, Client 1 is empty */
    assert(queue_enqueue(&qs, 0, &(Message){.message_id = 10}, &r) == LINKIT_OK);
    assert(queue_enqueue(&qs, 0, &(Message){.message_id = 11}, &r) == LINKIT_OK);
    assert(queue_enqueue(&qs, 0, &(Message){.message_id = 12}, &r) == LINKIT_OK);
    assert(queue_enqueue(&qs, 2, &(Message){.message_id = 20}, &r) == LINKIT_OK);
    assert(queue_enqueue(&qs, 2, &(Message){.message_id = 21}, &r) == LINKIT_OK);

    /* Expected rotation: 0 -> 2 -> 0 -> 2 -> 0, preserving per-client FIFO */
    unsigned long long expected[5] = {10, 20, 11, 21, 12};
    for (int i = 0; i < 5; i++) {
        Message out;
        assert(scheduler_pop_next(&sched, &qs, &out) == LINKIT_OK);
        assert(out.message_id == expected[i]);
    }

    scheduler_destroy(&sched);
    queue_system_destroy(&qs);
    printf("[PASS] test_round_robin_order\n");
}

static void test_oracle_labels_and_validation(void) {
    Scheduler sched;
    assert(scheduler_init(&sched, 4, POLICY_FCFS, 10, 2) == LINKIT_OK);

    /* Oracle unavailable without labels */
    char err[256];
    assert(scheduler_set_policy(&sched, POLICY_ORACLE, err, sizeof(err)) ==
           LINKIT_ERR_INVALID);
    /* AI-Fair unavailable when model is not loaded */
    assert(scheduler_set_policy(&sched, POLICY_AI_FAIR, err, sizeof(err)) ==
           LINKIT_ERR_INVALID);

    /* Load valid simulator/labels.txt */
    assert(oracle_load_labels(&sched.oracle_labels, "simulator/labels.txt", err,
                              sizeof(err)) == LINKIT_OK);
    assert(oracle_lookup_label(&sched.oracle_labels, "Maham") == LABEL_HONEST);
    assert(oracle_lookup_label(&sched.oracle_labels, "Flooder01") == LABEL_ABUSIVE);
    assert(fabs(oracle_weight_for_client(&sched.oracle_labels, 0, "Maham") - 1.00) < 1e-9);
    assert(fabs(oracle_weight_for_client(&sched.oracle_labels, 1, "Flooder01") - 0.20) < 1e-9);

    assert(scheduler_set_policy(&sched, POLICY_ORACLE, err, sizeof(err)) == LINKIT_OK);

    /* Invalid label file tests */
    const char *bad_file = "build/test_bad_labels.txt";
    FILE *fp = fopen(bad_file, "w");
    assert(fp != NULL);
    fprintf(fp, "Alice,honest\nAlice,abusive\n");
    fclose(fp);
    assert(oracle_load_labels(&sched.oracle_labels, bad_file, err, sizeof(err)) ==
           LINKIT_ERR_DUPLICATE);

    fp = fopen(bad_file, "w");
    assert(fp != NULL);
    fprintf(fp, "Alice,maybe\n");
    fclose(fp);
    assert(oracle_load_labels(&sched.oracle_labels, bad_file, err, sizeof(err)) ==
           LINKIT_ERR_INVALID);

    unlink(bad_file);
    assert(oracle_load_labels(&sched.oracle_labels, "nonexistent_labels.txt", err,
                              sizeof(err)) == LINKIT_ERR_IO);

    scheduler_destroy(&sched);
    printf("[PASS] test_oracle_labels_and_validation\n");
}

static void test_ai_fair_weight_formula(void) {
    assert(fabs(ai_fair_prob_to_weight(0.00) - 1.00) < 1e-9);
    assert(fabs(ai_fair_prob_to_weight(0.10) - 0.92) < 1e-9);
    assert(fabs(ai_fair_prob_to_weight(0.25) - 0.80) < 1e-9);
    assert(fabs(ai_fair_prob_to_weight(0.50) - 0.60) < 1e-9);
    assert(fabs(ai_fair_prob_to_weight(0.75) - 0.40) < 1e-9);
    assert(fabs(ai_fair_prob_to_weight(0.90) - 0.28) < 1e-9);
    assert(fabs(ai_fair_prob_to_weight(1.00) - 0.20) < 1e-9);
    /* Clamping */
    assert(fabs(ai_fair_prob_to_weight(-0.5) - 1.00) < 1e-9);
    assert(fabs(ai_fair_prob_to_weight(1.5) - 0.20) < 1e-9);
    printf("[PASS] test_ai_fair_weight_formula\n");
}

int main(void) {
    test_fcfs_order();
    test_round_robin_order();
    test_oracle_labels_and_validation();
    test_ai_fair_weight_formula();
    printf("All scheduler tests passed.\n");
    return 0;
}
