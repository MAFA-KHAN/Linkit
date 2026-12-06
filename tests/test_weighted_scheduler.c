#include "scheduler.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static Message make_client_msg(unsigned long long id, int cid, const char *user) {
    Message m;
    memset(&m, 0, sizeof(m));
    m.message_id = id;
    m.sender_id = cid;
    snprintf(m.sender, sizeof(m.sender), "%s", user);
    snprintf(m.recipient, sizeof(m.recipient), "*");
    snprintf(m.content, sizeof(m.content), "payload_%llu", id);
    m.is_public = 1;
    return m;
}

static void test_equal_weights_ratio(void) {
    QueueSystem qs;
    Scheduler sched;
    assert(queue_system_init(&qs, 2, 100, 200) == LINKIT_OK);
    assert(scheduler_init(&sched, 2, POLICY_AI_FAIR, 10, 2) == LINKIT_OK);
    ai_fair_set_model_available(&sched.ai_fair, 1);
    ai_fair_set_client_prob(&sched.ai_fair, 0, 0.0); /* weight 1.0 */
    ai_fair_set_client_prob(&sched.ai_fair, 1, 0.0); /* weight 1.0 */

    QueueDropReason r = DROP_NONE;
    for (int i = 0; i < 60; i++) {
        Message m0 = make_client_msg((unsigned long long)(1000 + i), 0, "Honest0");
        Message m1 = make_client_msg((unsigned long long)(2000 + i), 1, "Honest1");
        assert(queue_enqueue(&qs, 0, &m0, &r) == LINKIT_OK);
        assert(queue_enqueue(&qs, 1, &m1, &r) == LINKIT_OK);
    }

    int counts[2] = {0, 0};
    for (int i = 0; i < 60; i++) {
        Message out;
        assert(scheduler_pop_next(&sched, &qs, &out) == LINKIT_OK);
        counts[out.sender_id]++;
    }
    assert(counts[0] == 30 && counts[1] == 30);

    scheduler_destroy(&sched);
    queue_system_destroy(&qs);
    printf("[PASS] test_equal_weights_ratio\n");
}

static void test_5_to_1_ratio_and_fifo(void) {
    QueueSystem qs;
    Scheduler sched;
    assert(queue_system_init(&qs, 2, 200, 400) == LINKIT_OK);
    assert(scheduler_init(&sched, 2, POLICY_AI_FAIR, 10, 2) == LINKIT_OK);
    ai_fair_set_model_available(&sched.ai_fair, 1);
    ai_fair_set_client_prob(&sched.ai_fair, 0, 0.0); /* weight = 1.00 */
    ai_fair_set_client_prob(&sched.ai_fair, 1, 1.0); /* weight = 0.20 */

    QueueDropReason r = DROP_NONE;
    for (int i = 0; i < 150; i++) {
        Message m0 = make_client_msg((unsigned long long)(1000 + i), 0, "Honest");
        Message m1 = make_client_msg((unsigned long long)(2000 + i), 1, "Abusive");
        assert(queue_enqueue(&qs, 0, &m0, &r) == LINKIT_OK);
        assert(queue_enqueue(&qs, 1, &m1, &r) == LINKIT_OK);
    }

    int counts[2] = {0, 0};
    unsigned long long last_id[2] = {0, 0};
    /* Pop 120 messages while both queues remain continuously backlogged */
    for (int i = 0; i < 120; i++) {
        Message out;
        assert(scheduler_pop_next(&sched, &qs, &out) == LINKIT_OK);
        /* Verify per-client FIFO */
        assert(out.message_id > last_id[out.sender_id]);
        last_id[out.sender_id] = out.message_id;
        counts[out.sender_id]++;
    }

    /* 120 = 100 (weight 1.0) + 20 (weight 0.20) => exact 5:1 ratio, zero starvation */
    assert(counts[0] == 100);
    assert(counts[1] == 20);

    scheduler_destroy(&sched);
    queue_system_destroy(&qs);
    printf("[PASS] test_5_to_1_ratio_and_fifo\n");
}

static void test_3_to_1_ratio(void) {
    QueueSystem qs;
    Scheduler sched;
    assert(queue_system_init(&qs, 2, 200, 400) == LINKIT_OK);
    assert(scheduler_init(&sched, 2, POLICY_AI_FAIR, 10, 2) == LINKIT_OK);
    ai_fair_set_model_available(&sched.ai_fair, 1);
    ai_fair_set_client_prob(&sched.ai_fair, 0, 0.50); /* weight = 0.60 */
    ai_fair_set_client_prob(&sched.ai_fair, 1, 1.00); /* weight = 0.20 */

    QueueDropReason r = DROP_NONE;
    for (int i = 0; i < 120; i++) {
        Message m0 = make_client_msg((unsigned long long)(1000 + i), 0, "Med");
        Message m1 = make_client_msg((unsigned long long)(2000 + i), 1, "Abusive");
        assert(queue_enqueue(&qs, 0, &m0, &r) == LINKIT_OK);
        assert(queue_enqueue(&qs, 1, &m1, &r) == LINKIT_OK);
    }

    int counts[2] = {0, 0};
    for (int i = 0; i < 80; i++) {
        Message out;
        assert(scheduler_pop_next(&sched, &qs, &out) == LINKIT_OK);
        counts[out.sender_id]++;
    }

    /* 80 = 60 (weight 0.60) + 20 (weight 0.20) => exact 3:1 ratio */
    assert(counts[0] == 60);
    assert(counts[1] == 20);

    scheduler_destroy(&sched);
    queue_system_destroy(&qs);
    printf("[PASS] test_3_to_1_ratio\n");
}

static void test_inactive_reentry_resets_deficit(void) {
    QueueSystem qs;
    Scheduler sched;
    assert(queue_system_init(&qs, 2, 20, 40) == LINKIT_OK);
    assert(scheduler_init(&sched, 2, POLICY_AI_FAIR, 10, 2) == LINKIT_OK);
    ai_fair_set_model_available(&sched.ai_fair, 1);
    ai_fair_set_client_prob(&sched.ai_fair, 0, 0.5); /* weight = 0.60 */
    ai_fair_set_client_prob(&sched.ai_fair, 1, 0.5); /* weight = 0.60 */

    QueueDropReason r = DROP_NONE;
    Message m0 = make_client_msg(1, 0, "User0");
    assert(queue_enqueue(&qs, 0, &m0, &r) == LINKIT_OK);
    /* Popping User0's only message empties its queue -> deficit must reset to 0.0 */
    Message out;
    assert(scheduler_pop_next(&sched, &qs, &out) == LINKIT_OK);
    assert(out.message_id == 1);
    assert(sched.wstates[0].has_pending_messages == 0);
    assert(fabs(sched.wstates[0].deficit) < 1e-12);

    /* Re-enter active list */
    Message m0b = make_client_msg(2, 0, "User0");
    assert(queue_enqueue(&qs, 0, &m0b, &r) == LINKIT_OK);
    assert(scheduler_pop_next(&sched, &qs, &out) == LINKIT_OK);
    assert(out.message_id == 2);

    scheduler_destroy(&sched);
    queue_system_destroy(&qs);
    printf("[PASS] test_inactive_reentry_resets_deficit\n");
}

static void test_oracle_and_ai_fair_identical_wdrr(void) {
    QueueSystem qs_o, qs_a;
    Scheduler sc_o, sc_a;
    assert(queue_system_init(&qs_o, 2, 50, 100) == LINKIT_OK);
    assert(queue_system_init(&qs_a, 2, 50, 100) == LINKIT_OK);
    assert(scheduler_init(&sc_o, 2, POLICY_FCFS, 10, 2) == LINKIT_OK);
    assert(scheduler_init(&sc_a, 2, POLICY_FCFS, 10, 2) == LINKIT_OK);

    char err[256];
    assert(oracle_load_labels(&sc_o.oracle_labels, "simulator/labels.txt", err,
                              sizeof(err)) == LINKIT_OK);
    assert(scheduler_set_policy(&sc_o, POLICY_ORACLE, err, sizeof(err)) == LINKIT_OK);

    ai_fair_set_model_available(&sc_a.ai_fair, 1);
    ai_fair_set_client_prob(&sc_a.ai_fair, 0, 0.0); /* weight 1.00 == honest */
    ai_fair_set_client_prob(&sc_a.ai_fair, 1, 1.0); /* weight 0.20 == abusive */
    assert(scheduler_set_policy(&sc_a, POLICY_AI_FAIR, err, sizeof(err)) == LINKIT_OK);

    QueueDropReason r = DROP_NONE;
    for (int i = 0; i < 30; i++) {
        Message mo0 = make_client_msg((unsigned long long)(100 + i), 0, "Maham");
        Message mo1 = make_client_msg((unsigned long long)(200 + i), 1, "Flooder01");
        assert(queue_enqueue(&qs_o, 0, &mo0, &r) == LINKIT_OK);
        assert(queue_enqueue(&qs_o, 1, &mo1, &r) == LINKIT_OK);

        Message ma0 = make_client_msg((unsigned long long)(100 + i), 0, "Maham");
        Message ma1 = make_client_msg((unsigned long long)(200 + i), 1, "Flooder01");
        assert(queue_enqueue(&qs_a, 0, &ma0, &r) == LINKIT_OK);
        assert(queue_enqueue(&qs_a, 1, &ma1, &r) == LINKIT_OK);
    }

    for (int i = 0; i < 60; i++) {
        Message out_o, out_a;
        assert(scheduler_pop_next(&sc_o, &qs_o, &out_o) == LINKIT_OK);
        assert(scheduler_pop_next(&sc_a, &qs_a, &out_a) == LINKIT_OK);
        assert(out_o.message_id == out_a.message_id);
        assert(out_o.sender_id == out_a.sender_id);
    }

    scheduler_destroy(&sc_o);
    scheduler_destroy(&sc_a);
    queue_system_destroy(&qs_o);
    queue_system_destroy(&qs_a);
    printf("[PASS] test_oracle_and_ai_fair_identical_wdrr\n");
}

int main(void) {
    test_equal_weights_ratio();
    test_5_to_1_ratio_and_fifo();
    test_3_to_1_ratio();
    test_inactive_reentry_resets_deficit();
    test_oracle_and_ai_fair_identical_wdrr();
    printf("All weighted scheduler (WDRR) tests passed.\n");
    return 0;
}
