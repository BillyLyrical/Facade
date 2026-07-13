#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <masque/masque-bind.h>

static double acc = 0, pending = 0;
static char op = 0;
static int new_num = 1;

static void update_display(masque_bind_t *b) {
    char buf[64];
    if (acc == (int)acc && acc < 1e15) snprintf(buf, sizeof(buf), "%.0f", acc);
    else snprintf(buf, sizeof(buf), "%g", acc);
    masque_bind_send_var_string(b, "display", buf);
}

static void on_signal(masque_bind_t *b, uint16_t surface_id, const char *name,
                      uint8_t type, const void *val,
                      uint16_t val_len, void *ud) {
    (void)surface_id; (void)val; (void)type; (void)val_len; (void)ud;

    if (strncmp(name, "digit_", 6) == 0) {
        int d = name[6] - '0';
        acc = new_num ? d : acc * 10 + d;
        new_num = 0;
        update_display(b);
    } else if (strcmp(name, "op_add") == 0) { pending = acc; op = '+'; new_num = 1; }
      else if (strcmp(name, "op_sub") == 0) { pending = acc; op = '-'; new_num = 1; }
      else if (strcmp(name, "op_mul") == 0) { pending = acc; op = '*'; new_num = 1; }
      else if (strcmp(name, "op_div") == 0) { pending = acc; op = '/'; new_num = 1; }
      else if (strcmp(name, "equals") == 0) {
        if (op == '+') acc = pending + acc;
        else if (op == '-') acc = pending - acc;
        else if (op == '*') acc = pending * acc;
        else if (op == '/' && acc != 0) acc = pending / acc;
        op = 0; new_num = 1;
        update_display(b);
        char ans[64];
        if (acc == (int)acc && acc < 1e15) snprintf(ans, sizeof(ans), "= %.0f", acc);
        else snprintf(ans, sizeof(ans), "= %g", acc);
        masque_bind_send_var_string(b, "answer", ans);
    } else if (strcmp(name, "clear") == 0) {
        acc = pending = 0; op = 0; new_num = 1;
        update_display(b);
        masque_bind_send_var_string(b, "answer", "");
    }
}

static void on_face_crashed(masque_bind_t *b, void *ud) {
    (void)b; (void)ud;
    fprintf(stderr, "face crashed\n");
}

static volatile int running = 1;

static void on_sigint(int sig) {
    (void)sig;
    running = 0;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc(len + 1);
    if (buf) { fread(buf, 1, len, f); buf[len] = 0; }
    fclose(f);
    return buf;
}

int main(int argc, char **argv) {
    const char *uri = getenv("MASQUE_BROKER_URI");
    if (!uri) uri = "unix:///home/masque/dev/Masque/tmp/.masque/sock/broker.sock";

    const char *bp_path = "calculator.masque";
    if (argc > 1) bp_path = argv[1];

    char *bp = read_file(bp_path);
    if (!bp) { fprintf(stderr, "cannot read %s\n", bp_path); return 1; }

    signal(SIGINT, on_sigint);

    masque_bind_t *b = masque_bind_connect(uri);
    if (!b) { fprintf(stderr, "connect failed\n"); return 1; }

    if (masque_bind_hello(b, "calculator", 0) != 0) {
        fprintf(stderr, "hello failed\n");
        masque_bind_disconnect(b);
        return 1;
    }

    if (masque_bind_register(b, bp) != 0) {
        fprintf(stderr, "register failed\n");
        masque_bind_disconnect(b);
        return 1;
    }
    free(bp);

    const char *sigs[] = {"digit_0","digit_1","digit_2","digit_3","digit_4",
                           "digit_5","digit_6","digit_7","digit_8","digit_9",
                           "op_add","op_sub","op_mul","op_div","equals","clear"};
    for (int i = 0; i < 16; i++)
        masque_bind_on_signal(b, sigs[i], on_signal, b);

    masque_bind_on_face_crashed(b, on_face_crashed, NULL);

    fprintf(stderr, "calculator: waiting for surface...\n");
    while (running && masque_bind_surface_id(b) == 0)
        masque_bind_poll(b, 100);

    if (masque_bind_surface_id(b) == 0) {
        fprintf(stderr, "timeout waiting for surface\n");
        masque_bind_disconnect(b);
        return 1;
    }

    fprintf(stderr, "calculator: surface %u ready\n", masque_bind_surface_id(b));
    update_display(b);

    while (running) {
        masque_bind_poll(b, 100);
        masque_bind_drain(b);
    }

    masque_bind_disconnect(b);
    return 0;
}
