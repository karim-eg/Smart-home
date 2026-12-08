#include "Config.h"
#include "secrets.h"

#ifndef ADMIN_PASSWORD_SALT
#define ADMIN_PASSWORD_SALT ""
#endif
#ifndef ADMIN_PASSWORD_HASH
#define ADMIN_PASSWORD_HASH ""
#endif

IPAddress LOCAL_IP(192, 168, 100, 50);
IPAddress GATEWAY_IP(192, 168, 100, 1);
IPAddress SUBNET_MASK(255, 255, 255, 0);

const char* ADMIN_SALT = ADMIN_PASSWORD_SALT;
const char* ADMIN_HASH = ADMIN_PASSWORD_HASH;
