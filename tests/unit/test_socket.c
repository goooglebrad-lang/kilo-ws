// Requirements: COM-T-012, SYS-F-002
#include "unity.h"

#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include "hal/host/socket.h"

void setUp(void) {}
void tearDown(void) {}

static void test_closed_peer_reports_error_without_killing_owner(void)
{
    int pair[2];
    TEST_ASSERT_EQUAL_INT(0, socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    close(pair[1]);
    pid_t child = fork();
    TEST_ASSERT_TRUE(child >= 0);
    if (child == 0) {
        signal(SIGPIPE, SIG_DFL);
        irr_http_stream_t stream;
        irr_socket_stream_init(&stream, pair[0]);
        const uint8_t byte = 'x';
        int result = stream.write(stream.ctx, &byte, 1);
        close(pair[0]);
        _exit(result == IRR_SOCKET_ERR ? 0 : 1);
    }
    close(pair[0]);
    int status = 0;
    TEST_ASSERT_EQUAL_INT(child, waitpid(child, &status, 0));
    TEST_ASSERT_TRUE(WIFEXITED(status));
    TEST_ASSERT_EQUAL_INT(0, WEXITSTATUS(status));
}

static void test_connected_peer_receives_complete_payload(void)
{
    int pair[2];
    TEST_ASSERT_EQUAL_INT(0, socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    irr_http_stream_t output, input;
    irr_socket_stream_init(&output, pair[0]);
    irr_socket_stream_init(&input, pair[1]);
    const uint8_t message[] = "complete bounded response";
    uint8_t received[sizeof(message)] = {0};
    TEST_ASSERT_EQUAL_INT(0, output.write(output.ctx, message, sizeof(message)));
    size_t got = 0;
    TEST_ASSERT_EQUAL_INT(0, input.read(input.ctx, received, sizeof(received), &got));
    TEST_ASSERT_EQUAL_size_t(sizeof(message), got);
    TEST_ASSERT_EQUAL_MEMORY(message, received, sizeof(message));
    close(pair[0]);
    close(pair[1]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_closed_peer_reports_error_without_killing_owner);
    RUN_TEST(test_connected_peer_receives_complete_payload);
    return UNITY_END();
}
