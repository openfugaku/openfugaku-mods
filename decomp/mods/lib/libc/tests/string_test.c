#include <assert.h>
#include <string.h>

int main(void)
{
    char source[64];
    char destination[64];
    assert(memset(source, 'a', sizeof source) == source);
    assert(memset(destination, 'z', sizeof destination) == destination);
    assert(memcpy(destination + 1, source + 1, 37) == destination + 1);
    assert(memcmp(destination + 1, source + 1, 37) == 0);
    assert(destination[0] == 'z' && destination[38] == 'z');

    strcpy(destination, "12345");
    assert(memmove(destination + 1, destination, 5) == destination + 1);
    destination[6] = '\0';
    assert(strcmp(destination, "112345") == 0);
    assert(memmove(destination, destination + 2, 5) == destination);
    assert(strcmp(destination, "2345") == 0);
    assert(strlen(destination) == 4);
    assert(strstr(destination, "34") == destination + 1);
    return 0;
}
