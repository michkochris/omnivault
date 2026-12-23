/*******************************************************************************
 * Omnivault / Upper Echelon (/INIT)
 * Native Zero-Heap C++20 Unit Test Runner for Titan DAG, Layer 0 Config/FSM,
 * A/B Ping-Pong state.shm Torn-Write Recovery, & Post-pidfd_open Ownership
 *
 * - Filename:    test_titan_dag.cc
 * - Language:    C++20 (-std=c++20 -fno-exceptions -fno-rtti -DECHELON_UNIT_TEST)
 * - License:     GNU General Public License v3.0 (GPLv3)
 ******************************************************************************/

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

#include "omni_titan.cc"

static int g_pass = 0;
static int g_fail = 0;

static void check(bool cond, const char *label) {
    if (cond) {
        g_pass++;
        printf("  [PASS] %s\n", label);
    } else {
        g_fail++;
        printf("  [FAIL] %s\n", label);
    }
}

static bool write_text_file(const char *path, const char *content) {
    FILE *fp = fopen(path, "w");
    if (!fp) {
        return false;
    }
    fputs(content, fp);
    fclose(fp);
    return true;
}

static void test_dag_topo_and_wave_fanout() {
    printf("[Test 1] DAG topological order & in_degree == 0 fanout\n");
    echelon::TitanSupervisor sup;

    int a = sup.add_or_get_slot("udev-coldplug");
    int b = sup.add_or_get_slot("net-loopback");
    int c = sup.add_or_get_slot("syslogd");
    int d = sup.add_or_get_slot("sshd");

    echelon::copy_cstr(sup.slot_at(a)->exec_cmd, echelon::MAX_EXEC_LEN, "/bin/true");
    echelon::copy_cstr(sup.slot_at(b)->exec_cmd, echelon::MAX_EXEC_LEN, "/bin/true");
    echelon::copy_cstr(sup.slot_at(c)->exec_cmd, echelon::MAX_EXEC_LEN, "/bin/true");
    echelon::copy_cstr(sup.slot_at(d)->exec_cmd, echelon::MAX_EXEC_LEN, "/bin/true");

    echelon::parse_after_list(sup.slot_at(b), "udev-coldplug");
    echelon::parse_after_list(sup.slot_at(c), "udev-coldplug");
    echelon::parse_after_list(sup.slot_at(d), "net-loopback,syslogd");

    int cycles = sup.build_dag();
    check(cycles == 0, "Acyclic 4-node DAG reports 0 cycles");
    check(sup.topo_count() == 4, "All 4 nodes included in topological order");
    check(sup.slot_at(a)->unmet_deps == 0, "Wave 0 root has unmet_deps == 0");
    check(sup.slot_at(b)->unmet_deps == 1, "net-loopback has 1 unmet dep");
    check(sup.slot_at(d)->unmet_deps == 2, "sshd has 2 unmet deps (fan-in)");
    check(sup.topo_at(0) == a, "udev-coldplug is scheduled first");
    check(sup.topo_at(3) == d, "sshd is scheduled last");
}

static void test_dag_cycle_detection() {
    printf("[Test 2] Kahn's algorithm cycle detection (A -> B -> A)\n");
    echelon::TitanSupervisor sup;

    int ok = sup.add_or_get_slot("root-ok");
    int a  = sup.add_or_get_slot("cycle-a");
    int b  = sup.add_or_get_slot("cycle-b");

    echelon::parse_after_list(sup.slot_at(a), "cycle-b");
    echelon::parse_after_list(sup.slot_at(b), "cycle-a");

    int cycles = sup.build_dag();
    check(cycles == 2, "2 cyclic units detected");
    check(!sup.slot_at(ok)->in_cycle, "Non-cyclic root-ok remains valid");
    check(sup.slot_at(a)->in_cycle && utility_sm_state(&sup.slot_at(a)->sm) == (int)ECHELON_SVC_FAILED,
          "cycle-a transitioned to ECHELON_SVC_FAILED (ELOOP)");
    check(sup.slot_at(b)->in_cycle && utility_sm_state(&sup.slot_at(b)->sm) == (int)ECHELON_SVC_FAILED,
          "cycle-b transitioned to ECHELON_SVC_FAILED (ELOOP)");
    check(sup.topo_count() == 1 && sup.topo_at(0) == ok, "Only acyclic unit enters topo_order");
}

static void test_layer0_config_overlay_and_prep_pool() {
    printf("[Test 3] Layer 0 utility_config /etc + /run overlay & bounded prep pool\n");
    char base_dir[] = "/tmp/echelon_test_XXXXXX";
    char *tmp = mkdtemp(base_dir);
    check(tmp != nullptr, "Created temporary test root");
    if (!tmp) {
        return;
    }

    char etc_dir[256];
    char run_dir[256];
    snprintf(etc_dir, sizeof(etc_dir), "%s/etc", tmp);
    snprintf(run_dir, sizeof(run_dir), "%s/run", tmp);
    mkdir(etc_dir, 0755);
    mkdir(run_dir, 0755);

    char f1[300], f2[300], f3[300], f4[300], f5[300];
    snprintf(f1, sizeof(f1), "%s/syslogd.svc", etc_dir);
    snprintf(f2, sizeof(f2), "%s/syslogd.svc", run_dir);
    snprintf(f3, sizeof(f3), "%s/net.svc", etc_dir);
    snprintf(f4, sizeof(f4), "%s/sshd.svc", etc_dir);
    snprintf(f5, sizeof(f5), "%s/cron.svc", etc_dir);

    write_text_file(f1,
        "[Service]\n"
        "name=syslogd\n"
        "exec=/bin/sh -c true\n"
        "type=longrun\n"
        "ready_fd=3\n"
        "memory_max=32M\n"
    );
    /* /run overlay overrides memory_max and adds listen_socket */
    write_text_file(f2,
        "memory_max=64M\n"
        "listen_socket=unix:/run/echelon/syslog.sock\n"
    );
    write_text_file(f3, "name=net\nexec=/bin/sh -c true\ntype=oneshot\n");
    write_text_file(f4, "name=sshd\nexec=/bin/sh -c true\nafter=net,syslogd\nlisten_socket=tcp:2222\n");
    write_text_file(f5, "name=cron\nexec=/bin/sh -c true\nafter=syslogd\n");

    echelon::TitanSupervisor sup;
    sup.load_and_prep_services(etc_dir, run_dir);
    int cycles = sup.build_dag();

    check(sup.node_count() == 4, "Loaded 4 merged services across /etc + /run via worker pool");
    check(cycles == 0, "Overlayed service graph is acyclic");

    int sys_idx = sup.find_slot_by_name("syslogd");
    const echelon::ServiceSlot *s = sup.slot_at(sys_idx);
    check(sys_idx >= 0 && s != nullptr, "Found syslogd unit");
    if (s != nullptr) {
        check(strcmp(s->memory_max, "64M") == 0, "/run overlay overrode memory_max=64M");
        check(strcmp(s->listen_socket, "unix:/run/echelon/syslog.sock") == 0,
              "/run overlay applied listen_socket=unix:/run/echelon/syslog.sock");
        check(s->ready_fd_target == 3, "Base /etc ready_fd=3 preserved under overlay");
        check(s->elf_valid, "Layer 0 utility_antimatter accepted host /bin/sh ELF");
    }

    unlink(f1); unlink(f2); unlink(f3); unlink(f4); unlink(f5);
    rmdir(etc_dir); rmdir(run_dir); rmdir(tmp);
}

static void test_layer0_fsm_transitions() {
    printf("[Test 4] Layer 0 utility_state service lifecycle FSM\n");
    echelon::ServiceSlot s;
    echelon::TitanSupervisor::init_slot_defaults(&s);

    check(utility_sm_state(&s.sm) == (int)ECHELON_SVC_STOPPED, "Starts in STOPPED");
    check(utility_sm_step(&s.sm, echelon::SVC_EV_LAUNCH) == UTILITY_SUCCESS &&
          utility_sm_state(&s.sm) == (int)ECHELON_SVC_STARTING, "STOPPED -> STARTING");
    check(utility_sm_step(&s.sm, echelon::SVC_EV_READY) == UTILITY_SUCCESS &&
          utility_sm_state(&s.sm) == (int)ECHELON_SVC_READY, "STARTING -> READY");
    check(utility_sm_step(&s.sm, echelon::SVC_EV_RELOAD) == UTILITY_SUCCESS &&
          utility_sm_state(&s.sm) == (int)ECHELON_SVC_RELOADING, "READY -> RELOADING");
    check(utility_sm_step(&s.sm, echelon::SVC_EV_RELOAD_DONE) == UTILITY_SUCCESS &&
          utility_sm_state(&s.sm) == (int)ECHELON_SVC_READY, "RELOADING -> READY");
    check(utility_sm_step(&s.sm, echelon::SVC_EV_CRASH) == UTILITY_SUCCESS &&
          utility_sm_state(&s.sm) == (int)ECHELON_SVC_BACKOFF, "READY -> BACKOFF on crash");
    check(utility_sm_step(&s.sm, echelon::SVC_EV_BACKOFF_RETRY) == UTILITY_SUCCESS &&
          utility_sm_state(&s.sm) == (int)ECHELON_SVC_STARTING, "BACKOFF -> STARTING on retry");
}

static void test_ab_ping_pong_shm_torn_write() {
    printf("[Test 5] Guardrail #3: A/B ping-pong state.shm survives mid-write SIGKILL\n");
    static echelon_shm_table_t tbl;
    memset(&tbl, 0, sizeof(tbl));

    echelon_shm_buffer_t snap1;
    memset(&snap1, 0, sizeof(snap1));
    snap1.active_slots = 1;
    echelon::copy_cstr(snap1.entries[0].name, sizeof(snap1.entries[0].name), "sshd");
    snap1.entries[0].pid = 1042;
    snap1.entries[0].state = ECHELON_SVC_READY;

    int slot_a = echelon_shm_commit(&tbl, &snap1);
    check(slot_a == 0, "First commit lands in slot A (0)");
    check(echelon_shm_pick_latest(&tbl) == 0 && tbl.slots[0].generation == 1,
          "pick_latest selects slot A (gen=1)");

    echelon_shm_buffer_t snap2 = snap1;
    snap2.entries[0].pid = 2042;
    int slot_b = echelon_shm_commit(&tbl, &snap2);
    check(slot_b == 1, "Second commit ping-pongs into slot B (1)");
    check(echelon_shm_pick_latest(&tbl) == 1 && tbl.slots[1].generation == 2,
          "pick_latest selects slot B (gen=2)");

    /* Simulate SIGKILL tearing slot B mid-write by corrupting payload after gen bump */
    tbl.slots[1].entries[0].pid ^= 0xDEAD;
    int recovered = echelon_shm_pick_latest(&tbl);
    check(recovered == 0, "Corrupted slot B rejected; recovery falls back to valid slot A");
    check(tbl.slots[recovered].generation == 1 && tbl.slots[recovered].entries[0].pid == 1042,
          "Recovered intact slot A (gen=1, pid=1042)");

    echelon_shm_buffer_t local_copy;
    check(echelon_shm_read_snapshot(&tbl, 0, &local_copy) == 1 &&
          local_copy.entries[0].pid == 1042,
          "Race-free local-copy snapshot reader validates intact slot A");
    check(echelon_shm_read_snapshot(&tbl, 1, &local_copy) == 0,
          "Race-free local-copy snapshot reader rejects torn slot B");
}

static void test_post_pidfd_ownership_guard() {
    printf("[Test 6] Guardrail #4: /proc/<pid>/stat start_ticks & cgroup ownership guard\n");
    pid_t me = getpid();
    uint64_t ticks = 0;
    int rc = echelon_read_proc_start_ticks(me, &ticks);
    check(rc == 0 && ticks > 0, "Read live process start_ticks from /proc/self/stat");

    int ok = echelon_verify_pid_ownership(me, "self-unit", ticks, 0);
    check(ok == 1, "Matching start_ticks passes ownership verification");

    int bad_ticks = echelon_verify_pid_ownership(me, "self-unit", ticks + 99999ULL, 0);
    check(bad_ticks == 0, "Recycled PID with mismatched start_ticks is rejected");

    int bad_cg = echelon_verify_pid_ownership(me, "nonexistent-cg", ticks, 1);
    check(bad_cg == 0, "Strict cgroup match rejects process outside /echelon/nonexistent-cg");
}

int main() {
    printf("=== Echelon Titan Sovereign Unit Test Suite ===\n");
    test_dag_topo_and_wave_fanout();
    test_dag_cycle_detection();
    test_layer0_config_overlay_and_prep_pool();
    test_layer0_fsm_transitions();
    test_ab_ping_pong_shm_torn_write();
    test_post_pidfd_ownership_guard();
    printf("=== Results: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
