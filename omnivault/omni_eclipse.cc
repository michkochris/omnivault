/*
 * omni_eclipse.cc - Tier 3 Private Static TLS & ALPN Encapsulation Boundary
 * GPLv3 - Multi-Distro CA Probing & ALPN (http/1.1, h2)
 */

#include <string>
#include <vector>
#include <cstring>
#include <unistd.h>
#include <sys/stat.h>

class OmniEclipseTLS {
public:
    static const char* probe_ca_bundle() {
        const char* env_cert = std::getenv("SSL_CERT_FILE");
        if (env_cert && file_exists(env_cert)) {
            return env_cert;
        }

        const char* standard_paths[] = {
            "/etc/ssl/certs/ca-certificates.crt", /* Debian / Ubuntu / Arch */
            "/etc/pki/tls/certs/ca-bundle.crt",   /* Fedora / RHEL */
            "/etc/ssl/ca-bundle.pem"
        };

        for (const char* path : standard_paths) {
            if (file_exists(path)) {
                return path;
            }
        }
        return nullptr;
    }

private:
    static bool file_exists(const char* path) {
        struct stat buffer;
        return (stat(path, &buffer) == 0);
    }
};
