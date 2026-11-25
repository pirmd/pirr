#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "action.h"

uint64_t
pirr_action_cost(uint8_t kind) {
    switch (kind) {
    case PIRR_ACT_MOVE:  return PIRR_COST_MOVE_S;
    case PIRR_ACT_WAIT:  return PIRR_COST_WAIT_S;
    case PIRR_ACT_PLACE: return PIRR_COST_PLACE_S;
    default:             return 0;   /* PIRR_ACT_NONE: no clock advance */
    }
}

int
pirr_action_check_header(const char *line) {
    assert(line);
    return strncmp(line, PIRR_JOURNAL_MAGIC, strlen(PIRR_JOURNAL_MAGIC)) == 0;
}

int
pirr_action_parse(const char *line, pirr_action_t *out) {
    assert(line && out);

    while (*line == ' ' || *line == '\t')
        line++;
    if (*line == '\0' || *line == '\n' || *line == '\r' || *line == '#')
        return 0;

    char word[32], arg[32];
    int pos = 0;
    int n = sscanf(line, "%31s %31s %n", word, arg, &pos);
    if (n < 1)
        return -1;
    if (n == 2)   /* no trailing garbage after the second token */
        for (const char *p = line + pos; *p != '\0'; p++)
            if (*p != ' ' && *p != '\t' && *p != '\n' && *p != '\r')
                return -1;

    if (strcmp(word, "wait") == 0 && n == 1) {
        *out = PIRR_ACTION_WAIT;
        return 1;
    }
    if (strcmp(word, "place") == 0 && n == 1) {
        *out = PIRR_ACTION_PLACE;
        return 1;
    }
    if (strcmp(word, "move") == 0 && n == 2 && arg[1] == '\0') {
        switch (arg[0]) {
        case 'N': *out = (pirr_action_t){ PIRR_ACT_MOVE, 0, -1 }; return 1;
        case 'E': *out = (pirr_action_t){ PIRR_ACT_MOVE, 1, 0 };  return 1;
        case 'S': *out = (pirr_action_t){ PIRR_ACT_MOVE, 0, 1 };  return 1;
        case 'W': *out = (pirr_action_t){ PIRR_ACT_MOVE, -1, 0 }; return 1;
        default:  return -1;
        }
    }
    return -1;
}
