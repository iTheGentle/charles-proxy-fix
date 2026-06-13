//@iTheGentle

#include <sys/mman.h>
#include <signal.h>
#include <stdint.h>
#include <stddef.h>
#include <pthread.h>

void sigbus_handler(int sig, siginfo_t *si, void *ctx) {
    pthread_jit_write_protect_np(0);  // disable write protection for this thread
    uintptr_t page = (uintptr_t)si->si_addr & ~0x3FFF;
    mprotect((void*)(page - 0x4000), 0x10000, PROT_READ | PROT_WRITE | PROT_EXEC);
}

__attribute__((constructor))
void install_handler(void) {
    static char altstack[65536];
    stack_t ss = { .ss_sp = altstack, .ss_size = sizeof(altstack) };
    sigaltstack(&ss, NULL);
    
    struct sigaction sa = {};
    sa.sa_sigaction = sigbus_handler;
    sa.sa_flags = SA_SIGINFO | SA_RESTART | SA_ONSTACK;
    sigaction(SIGBUS, &sa, NULL);
    
    // Disable JIT write protection globally at startup
    pthread_jit_write_protect_np(0);
}


/*
to create a launcher sctipt:

cat > /usr/local/bin/charles << 'EOF'
#!/bin/zsh
DYLD_INSERT_LIBRARIES=/tmp/fix_codeheap.dylib /Applications/Charles.app/Contents/MacOS/Charles "$@"
EOF
chmod +x /usr/local/bin/charles


*/