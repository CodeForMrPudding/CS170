#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <sys/time.h>
#include <unistd.h>

// --- Constants ---
#define MAX_THREADS 128
#define STACK_SIZE 32767      // 32 KB stack for each thread
#define TIMER_INTERVAL_MS 50  // 50ms for round-robin scheduling quantum

// --- Type Definitions ---

// Represents the state of a thread
typedef enum {
    READY,
    RUNNING,
    EXITED
} thread_state_t;

// Thread Control Block (TCB) to store thread-specific information
typedef struct {
    pthread_t      id;
    jmp_buf        context;         // For setjmp/longjmp context switching
    void* stack;           // Pointer to the thread's allocated stack
    thread_state_t state;           // Current state of the thread
    void *(*start_routine)(void *); // The function the thread will execute
    void * arg;             // Argument to the start_routine
    void * return_value;    // To store the return value for a potential pthread_join
} TCB;

// --- Global Variables ---
static TCB tcb_table[MAX_THREADS];     // Array to hold all TCBs
static int current_thread_index = -1;  // Index of the currently running thread
static int active_threads = 0;         // Count of active (READY or RUNNING) threads
static int is_initialized = 0;         // Flag to check if the library is initialized
static pthread_t next_thread_id = 0;   // A simple counter for generating unique thread IDs

// --- Forward Declarations ---
static void schedule(int signum);
static void initialize_threads();

// --- Pointer Mangling ---
/**
 * @brief Mangles a pointer for use with setjmp/longjmp on 64-bit Linux.
 * This is required due to security features in glibc.
 * @param p The pointer (as a long int) to mangle.
 * @return The mangled pointer.
 */
static long int i64_ptr_mangle(long int p) {
    long int ret;
    asm(" mov %1, %%rax;\n"
        " xor %%fs:0x30, %%rax;"
        " rol $0x11, %%rax;"
        " mov %%rax, %0;"
        : "=r"(ret)
        : "r"(p)
        : "%rax"
    );
    return ret;
}

// --- Scheduler ---
/**
 * @brief The scheduler function, triggered by a SIGALRM.
 * It saves the context of the current thread and switches to the next available thread
 * in a round-robin fashion.
 */
static void schedule(int signum) {
    // Save the context of the currently running thread.
    // The first time through, setjmp returns 0. When longjmp switches back to this
    // thread, setjmp will return a non-zero value, and we simply return to continue execution.
    if (setjmp(tcb_table[current_thread_index].context) != 0) {
        return;
    }

    // Find the next READY thread to run
    int next_thread_index = -1;
    int start_index = (current_thread_index + 1) % MAX_THREADS;
    for (int i = 0; i < MAX_THREADS; i++) {
        int idx = (start_index + i) % MAX_THREADS;
        if (tcb_table[idx].state == READY) {
            next_thread_index = idx;
            break;
        }
    }

    // If another READY thread is found, switch to it
    if (next_thread_index != -1) {
        // If the current thread was running, set it back to READY
        if (tcb_table[current_thread_index].state == RUNNING) {
            tcb_table[current_thread_index].state = READY;
        }

        // Switch to the new thread
        current_thread_index = next_thread_index;
        tcb_table[current_thread_index].state = RUNNING;
        longjmp(tcb_table[current_thread_index].context, 1);
    }
    // If no other ready thread is found, the current thread continues execution.
}

// --- Thread Wrapper ---
/**
 * @brief A wrapper function that is the actual entry point for all new threads.
 * It calls the user-provided start routine and then ensures pthread_exit is called.
 */
static void pthread_start_wrapper() {
    TCB *current_tcb = &tcb_table[current_thread_index];
    void *ret_val = current_tcb->start_routine(current_tcb->arg);
    pthread_exit(ret_val);
}

// --- Initialization ---
/**
 * @brief Initializes the thread subsystem. Called on the first pthread_create.
 * It sets up the TCB for the main thread and installs the signal handler and timer.
 */
static void initialize_threads() {
    // Initialize the TCB table
    for (int i = 0; i < MAX_THREADS; ++i) {
        tcb_table[i].state = EXITED;
        tcb_table[i].stack = NULL;
    }

    // Create a TCB for the main thread (thread 0)
    current_thread_index = 0;
    tcb_table[0].id = next_thread_id++;
    tcb_table[0].state = RUNNING;
    tcb_table[0].stack = NULL; // Main thread uses the process's default stack
    active_threads = 1;

    // Set up the signal handler for SIGALRM to point to our scheduler
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = &schedule;
    sa.sa_flags = SA_NODEFER; // Allow receiving a new signal while the handler is running
    sigaction(SIGALRM, &sa, NULL);

    // Start the periodic timer to trigger the scheduler
    struct itimerval timer;
    timer.it_value.tv_sec = 0;
    timer.it_value.tv_usec = TIMER_INTERVAL_MS * 1000;
    timer.it_interval.tv_sec = 0;
    timer.it_interval.tv_usec = TIMER_INTERVAL_MS * 1000;
    setitimer(ITIMER_REAL, &timer, NULL);
    
    is_initialized = 1;
}

// --- Pthread API Implementation ---

int pthread_create(pthread_t *restrict thread, const pthread_attr_t *restrict attr,
                   void *(*start_routine)(void *), void *restrict arg) {
    if (!is_initialized) {
        initialize_threads();
    }

    if (active_threads >= MAX_THREADS) {
        return -1; // Error: Maximum number of threads reached
    }

    // Find an available slot in the TCB table
    int new_thread_index = -1;
    for (int i = 0; i < MAX_THREADS; ++i) {
        if (tcb_table[i].state == EXITED) {
            new_thread_index = i;
            break;
        }
    }

    if (new_thread_index == -1) {
        return -1; // Should not happen if active_threads check passed
    }
    
    // Allocate a new stack for the thread
    void *stack = malloc(STACK_SIZE);
    if (!stack) {
        return -1; // Error: Out of memory
    }

    // Initialize the TCB for the new thread
    TCB *new_tcb = &tcb_table[new_thread_index];
    new_tcb->id = next_thread_id++;
    new_tcb->stack = stack;
    new_tcb->state = READY;
    new_tcb->start_routine = start_routine;
    new_tcb->arg = arg;
    
    // Create the initial context for the new thread
    setjmp(new_tcb->context);

    // Modify the jmp_buf to set the new stack pointer (RSP) and program counter (PC)
    // The stack grows downwards, so we point RSP to the top of the allocated memory.
    void *stack_top = new_tcb->stack + STACK_SIZE;

    // As per the ABI, we use indices 6 and 7 for RSP and PC respectively.
    new_tcb->context[0].__jmpbuf[6] = i64_ptr_mangle((long int)stack_top);
    new_tcb->context[0].__jmpbuf[7] = i64_ptr_mangle((long int)pthread_start_wrapper);

    active_threads++;
    *thread = new_tcb->id;

    return 0; // Success
}

void pthread_exit(void *value_ptr) {
    // Mark the current thread as EXITED and clean up its resources
    TCB *exiting_tcb = &tcb_table[current_thread_index];
    exiting_tcb->state = EXITED;
    exiting_tcb->return_value = value_ptr;
    
    // Free the stack, but not for the main thread
    if(exiting_tcb->stack != NULL) {
        free(exiting_tcb->stack);
        exiting_tcb->stack = NULL;
    }

    active_threads--;
    
    // If this was the last thread, exit the entire process
    if (active_threads == 0) {
        exit(0);
    }
    
    // Call the scheduler to switch to a different thread.
    // This function will never return for the exiting thread.
    schedule(SIGALRM);
    
    // This line should be unreachable
    __builtin_unreachable();
}

pthread_t pthread_self(void) {
    // Return the ID of the currently running thread
    return tcb_table[current_thread_index].id;
}