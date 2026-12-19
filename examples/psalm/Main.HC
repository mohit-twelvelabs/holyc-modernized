#include "cJSON.h"

cJSON *psalm = cJSON_Parse("{\"psalm\": 23, \"verse\": \"The Lord is my shepherd\"}");
"Psalm %d: %s\n", cJSON_GetObjectItem(psalm, "psalm")->valueint,
                  cJSON_GetObjectItem(psalm, "verse")->valuestring;
cJSON_Delete(psalm);
