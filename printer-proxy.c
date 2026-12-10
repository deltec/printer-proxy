#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <ctype.h>
#include <signal.h>
#include <pthread.h>

#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>

#define CONFIG_FILE "/etc/printer-proxy.conf"
#define BUFFER_SIZE 4096

typedef struct {
    char listen_ip[64];
    int listen_port;

    char printer_ip[64];
    int printer_port;

    int buzzer_enabled;
    int debug;
} config_t;

typedef struct {
    int client_fd;
} client_data_t;

static config_t config = {
    .listen_ip = "0.0.0.0",
    .listen_port = 9100,
    .printer_ip = "192.168.1.251",
    .printer_port = 9100,
    .buzzer_enabled = 1,
    .debug = 0
};

static volatile sig_atomic_t running = 1;

static pthread_mutex_t log_mutex =
    PTHREAD_MUTEX_INITIALIZER;

static const unsigned char BUZZER[] = {
    27, 112, 0, 25, 250
};


// ==================================
// LOGGING
// ==================================

#define LOG_ERROR(...) do { \
    pthread_mutex_lock(&log_mutex); \
    fprintf(stderr, "[ERROR] "); \
    fprintf(stderr, __VA_ARGS__); \
    fprintf(stderr, "\n"); \
    fflush(stderr); \
    pthread_mutex_unlock(&log_mutex); \
} while (0)

#define LOG_INFO(level, ...) do { \
    if (config.debug >= level) { \
        pthread_mutex_lock(&log_mutex); \
        printf(__VA_ARGS__); \
        printf("\n"); \
        fflush(stdout); \
        pthread_mutex_unlock(&log_mutex); \
    } \
} while (0)


// ==================================
// SIGNAL HANDLING
// ==================================

static void handle_signal(int sig)
{
    (void)sig;
    running = 0;
}


// ==================================
// CONFIGURATION
// ==================================

static char *trim(char *str)
{
    while (isspace((unsigned char)*str))
        str++;

    char *end = str + strlen(str);

    while (end > str &&
           isspace((unsigned char)end[-1]))
        end--;

    *end = '\0';

    return str;
}

static int load_config(void)
{
    FILE *file = fopen(CONFIG_FILE, "r");

    if (!file) {
        LOG_ERROR("Cannot open config file: %s",
                  CONFIG_FILE);
        return -1;
    }

    char line[256];

    while (fgets(line, sizeof(line), file)) {

        char *p = trim(line);

        if (*p == '#' || *p == '\0')
            continue;

        char *separator = strchr(p, '=');

        if (!separator)
            continue;

        *separator = '\0';

        char *key = trim(p);
        char *value = trim(separator + 1);

        if (strcmp(key, "LISTEN_IP") == 0) {
            snprintf(config.listen_ip,
                     sizeof(config.listen_ip),
                     "%s", value);
        }
        else if (strcmp(key, "LISTEN_PORT") == 0) {
            config.listen_port = atoi(value);
        }
        else if (strcmp(key, "PRINTER_IP") == 0) {
            snprintf(config.printer_ip,
                     sizeof(config.printer_ip),
                     "%s", value);
        }
        else if (strcmp(key, "PRINTER_PORT") == 0) {
            config.printer_port = atoi(value);
        }
        else if (strcmp(key, "BUZZER_ENABLED") == 0) {
            config.buzzer_enabled = atoi(value) != 0;
        }
        else if (strcmp(key, "DEBUG") == 0) {
            config.debug = atoi(value);
        }
    }

    fclose(file);

    if (config.listen_port < 1 ||
        config.listen_port > 65535 ||
        config.printer_port < 1 ||
        config.printer_port > 65535 ||
        config.debug < 0 ||
        config.debug > 2) {

        LOG_ERROR("Invalid configuration values");
        return -1;
    }

    struct in_addr address;

    if (inet_pton(AF_INET, config.listen_ip,
                  &address) != 1) {
        LOG_ERROR("Invalid LISTEN_IP");
        return -1;
    }

    if (inet_pton(AF_INET, config.printer_ip,
                  &address) != 1) {
        LOG_ERROR("Invalid PRINTER_IP");
        return -1;
    }

    LOG_INFO(1, "Configuration loaded");
    LOG_INFO(1, "Listen: %s:%d",
             config.listen_ip, config.listen_port);
    LOG_INFO(1, "Printer: %s:%d",
             config.printer_ip, config.printer_port);
    LOG_INFO(1, "Buzzer: %s",
             config.buzzer_enabled ? "ON" : "OFF");
    LOG_INFO(1, "Debug level: %d", config.debug);

    return 0;
}


// ==================================
// SOCKET SEND
// ==================================

static int send_all(int sock,
                    const unsigned char *data,
                    size_t length)
{
    size_t total = 0;

    while (total < length) {

        ssize_t sent = send(
            sock,
            data + total,
            length - total,
            MSG_NOSIGNAL
        );

        if (sent < 0 && errno == EINTR)
            continue;

        if (sent <= 0)
            return -1;

        total += sent;
    }

    return 0;
}


// ==================================
// PRINTER CONNECTION
// ==================================

static int connect_printer(void)
{
    int sock = socket(AF_INET, SOCK_STREAM, 0);

    if (sock < 0) {
        LOG_ERROR("Printer socket: %s",
                  strerror(errno));
        return -1;
    }

    struct sockaddr_in addr = {0};

    addr.sin_family = AF_INET;
    addr.sin_port = htons(config.printer_port);

    inet_pton(AF_INET, config.printer_ip,
              &addr.sin_addr);

    if (connect(sock,
                (struct sockaddr *)&addr,
                sizeof(addr)) < 0) {

        LOG_ERROR("Printer connection failed: %s",
                  strerror(errno));

        close(sock);
        return -1;
    }

    return sock;
}


// ==================================
// HEX DEBUG
// ==================================

static void log_hex(const unsigned char *data,
                    size_t length)
{
    if (config.debug < 2)
        return;

    pthread_mutex_lock(&log_mutex);

    printf("[HEX] ");

    for (size_t i = 0; i < length; i++)
        printf("%02X ", data[i]);

    printf("\n");
    fflush(stdout);

    pthread_mutex_unlock(&log_mutex);
}


// ==================================
// CLIENT HANDLER
// ==================================

static void *handle_client(void *arg)
{
    client_data_t *client_data = arg;

    int client = client_data->client_fd;

    free(client_data);

    int printer = connect_printer();

    if (printer < 0) {
        close(client);
        return NULL;
    }

    LOG_INFO(1, "Lightspeed connected");

    unsigned char buffer[BUFFER_SIZE];

    int job_ok = 1;

    while (1) {

        ssize_t received = recv(
            client,
            buffer,
            sizeof(buffer),
            0
        );

        if (received == 0)
            break;

        if (received < 0) {

            if (errno == EINTR)
                continue;

            LOG_ERROR("Client receive failed: %s",
                      strerror(errno));

            job_ok = 0;
            break;
        }

        LOG_INFO(2, "Received %zd bytes", received);

        log_hex(buffer, (size_t)received);

        if (send_all(printer, buffer,
                     (size_t)received) < 0) {

            LOG_ERROR("Printer send failed: %s",
                      strerror(errno));

            job_ok = 0;
            break;
        }
    }

    // Buzzer only after a clean client disconnect
    if (job_ok && config.buzzer_enabled) {

        if (send_all(printer, BUZZER,
                     sizeof(BUZZER)) == 0) {

            LOG_INFO(1, "Buzzer command sent");

        } else {
            LOG_ERROR("Buzzer send failed: %s",
                      strerror(errno));
        }
    }

    close(printer);
    close(client);

    LOG_INFO(1, "Client disconnected");

    return NULL;
}


// ==================================
// MAIN SERVER
// ==================================

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IOLBF, 0);

    struct sigaction sa = {0};

    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    signal(SIGPIPE, SIG_IGN);

    if (load_config() != 0)
        return EXIT_FAILURE;

    int server = socket(AF_INET, SOCK_STREAM, 0);

    if (server < 0) {
        LOG_ERROR("Server socket failed: %s",
                  strerror(errno));
        return EXIT_FAILURE;
    }

    int opt = 1;

    setsockopt(server, SOL_SOCKET, SO_REUSEADDR,
               &opt, sizeof(opt));

    struct sockaddr_in addr = {0};

    addr.sin_family = AF_INET;
    addr.sin_port = htons(config.listen_port);

    inet_pton(AF_INET, config.listen_ip,
              &addr.sin_addr);

    if (bind(server,
             (struct sockaddr *)&addr,
             sizeof(addr)) < 0) {

        LOG_ERROR("Bind failed: %s", strerror(errno));
        close(server);
        return EXIT_FAILURE;
    }

    if (listen(server, SOMAXCONN) < 0) {

        LOG_ERROR("Listen failed: %s", strerror(errno));
        close(server);
        return EXIT_FAILURE;
    }

    LOG_INFO(0, "Printer proxy started");

    while (running) {

        client_data_t *data = malloc(sizeof(*data));

        if (!data) {
            LOG_ERROR("Memory allocation failed");
            continue;
        }

        data->client_fd = accept(server, NULL, NULL);

        if (data->client_fd < 0) {

            free(data);

            if (errno == EINTR)
                continue;

            if (!running)
                break;

            LOG_ERROR("Accept failed: %s",
                      strerror(errno));

            continue;
        }

        pthread_t thread;

        if (pthread_create(&thread, NULL,
                           handle_client, data) != 0) {

            LOG_ERROR("Thread creation failed");

            close(data->client_fd);
            free(data);
            continue;
        }

        pthread_detach(thread);
    }

    close(server);

    LOG_INFO(0, "Printer proxy stopped");

    return EXIT_SUCCESS;
}
