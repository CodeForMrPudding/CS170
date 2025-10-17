#include <iostream>
#include <vector>
#include <string>
#include <sstream>
#include <cstring>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <fcntl.h>
#include <signal.h>

// Data structure to hold a single parsed command and its properties.
struct Command {
    std::vector<char*> argv; // Argument vector for execvp (e.g., {"ls", "-l", nullptr})
    char* infile = nullptr;  // Input redirection file
    char* outfile = nullptr; // Output redirection file
};

// Global flag to control the display of the shell prompt.
bool show_prompt = true;

// Forward declarations of helper functions.
void sigchld_handler(int sig);
void print_error(const std::string& msg);
std::string preprocess_line(const std::string& line);
bool parse_line(const std::string& line, std::vector<Command>& commands, bool& background);
void execute_commands(std::vector<Command>& commands, bool background);
char* strdup_cpp(const char* s);
void cleanup_commands(std::vector<Command>& commands);

/**
 * @brief Main function: entry point of the shell.
 */
int main(int argc, char* argv[]) {
    // Check for '-n' command-line argument to suppress the prompt.
    if (argc > 1 && strcmp(argv[1], "-n") == 0) {
        show_prompt = false;
    }

    // Register the signal handler for SIGCHLD to reap zombie processes.
    signal(SIGCHLD, sigchld_handler);

    char line_buffer[512];

    // Main shell loop: read, parse, execute.
    while (true) {
        if (show_prompt) {
            printf("shell: ");
            fflush(stdout);
        }

        // Read a line of input from the user.
        if (fgets(line_buffer, sizeof(line_buffer), stdin) == NULL) {
            // EOF (Ctrl-D) detected, exit cleanly.
            if(show_prompt) printf("\n");
            break;
        }

        std::string line(line_buffer);
        // Ignore empty lines.
        if (line.find_first_not_of(" \t\n") == std::string::npos) {
            continue;
        }

        std::vector<Command> commands;
        bool background = false;

        // Parse the line into a sequence of commands.
        if (parse_line(line, commands, background)) {
            // If parsing is successful, execute the commands.
            if (!commands.empty()) {
                execute_commands(commands, background);
            }
        }

        // Free memory allocated during parsing.
        cleanup_commands(commands);
    }

    return 0;
}

/**
 * @brief Signal handler for SIGCHLD.
 * It reaps all terminated child processes to prevent them from becoming zombies.
 */
void sigchld_handler(int sig) {
    (void)sig; // Unused parameter
    // Use a loop with WNOHANG to reap all children that have exited.
    while (waitpid(-1, NULL, WNOHANG) > 0);
}

/**
 * @brief Prints an error message to stderr, prefixed with "ERROR: ".
 */
void print_error(const std::string& msg) {
    fprintf(stderr, "ERROR: %s\n", msg.c_str());
}

/**
 * @brief Duplicates a C-style string using new[].
 */
char* strdup_cpp(const char* s) {
    char* d = new char[strlen(s) + 1];
    strcpy(d, s);
    return d;
}

/**
 * @brief Frees the dynamically allocated memory within a vector of Commands.
 */
void cleanup_commands(std::vector<Command>& commands) {
    for (auto& cmd : commands) {
        for (char* arg : cmd.argv) {
            delete[] arg;
        }
        delete[] cmd.infile;
        delete[] cmd.outfile;
    }
}

/**
 * @brief Inserts spaces around meta-characters to simplify tokenization.
 * Example: "ls>out" becomes " ls > out ".
 */
std::string preprocess_line(const std::string& line) {
    std::string result = "";
    for (char c : line) {
        if (c == '<' || c == '>' || c == '|' || c == '&') {
            result += " ";
            result += c;
            result += " ";
        } else {
            result += c;
        }
    }
    return result;
}

/**
 * @brief Parses a raw input line into a vector of Command structs.
 * @return True on successful parse, false on syntax error.
 */
bool parse_line(const std::string& line, std::vector<Command>& commands, bool& background) {
    std::string preprocessed = preprocess_line(line);
    std::istringstream iss(preprocessed);
    std::vector<std::string> tokens;
    std::string token;

    // Tokenize the preprocessed string by whitespace.
    while (iss >> token) {
        tokens.push_back(token);
    }

    if (tokens.empty()) return true;

    // Check for background operator '&' at the end.
    if (tokens.back() == "&") {
        background = true;
        tokens.pop_back();
        // Ensure no other '&' exists.
        for (const auto& t : tokens) {
            if (t == "&") {
                print_error("Invalid use of '&'");
                return false;
            }
        }
    }

    if (tokens.empty()) {
        if (background) print_error("Invalid null command");
        return !background;
    }

    // Split tokens into command segments based on the pipe '|' operator.
    size_t cmd_start_idx = 0;
    for (size_t i = 0; i <= tokens.size(); ++i) {
        if (i == tokens.size() || tokens[i] == "|") {
            if (i == cmd_start_idx) {
                print_error("Invalid null command");
                return false;
            }

            Command current_cmd;
            bool next_is_infile = false;
            bool next_is_outfile = false;

            // Process tokens for the current command segment.
            for (size_t j = cmd_start_idx; j < i; ++j) {
                const std::string& t = tokens[j];
                if (t == "<") {
                    if (current_cmd.infile) { print_error("Multiple input redirections"); return false; }
                    next_is_infile = true;
                } else if (t == ">") {
                    if (current_cmd.outfile) { print_error("Multiple output redirections"); return false; }
                    next_is_outfile = true;
                } else if (next_is_infile) {
                    current_cmd.infile = strdup_cpp(t.c_str());
                    next_is_infile = false;
                } else if (next_is_outfile) {
                    current_cmd.outfile = strdup_cpp(t.c_str());
                    next_is_outfile = false;
                } else {
                    current_cmd.argv.push_back(strdup_cpp(t.c_str()));
                }
            }

            if (next_is_infile || next_is_outfile) { print_error("Missing redirection file"); return false; }
            if (current_cmd.argv.empty()) { print_error("Invalid null command"); return false; }

            current_cmd.argv.push_back(nullptr); // Null-terminate for execvp.
            commands.push_back(current_cmd);

            cmd_start_idx = i + 1;
        }
    }

    // Final validation of redirection rules.
    for (size_t i = 0; i < commands.size(); ++i) {
        if (commands[i].infile && i > 0) {
            print_error("Input redirection only allowed for the first command");
            return false;
        }
        if (commands[i].outfile && i < commands.size() - 1) {
            print_error("Output redirection only allowed for the last command");
            return false;
        }
    }

    return true;
}

/**
 * @brief Executes a pipeline of one or more commands.
 */
void execute_commands(std::vector<Command>& commands, bool background) {
    int num_commands = commands.size();
    std::vector<pid_t> pids(num_commands);
    std::vector<int[2]> pipes(num_commands - 1);

    // Create all necessary pipes before forking.
    for (int i = 0; i < num_commands - 1; ++i) {
        if (pipe(pipes[i]) < 0) { perror("pipe"); return; }
    }

    // Fork a child process for each command in the pipeline.
    for (int i = 0; i < num_commands; ++i) {
        pids[i] = fork();
        if (pids[i] < 0) { perror("fork"); return; }

        if (pids[i] == 0) { // --- Child Process ---
            // Set up I/O redirections.
            if (i == 0 && commands[i].infile) { // First command input
                int fd_in = open(commands[i].infile, O_RDONLY);
                if (fd_in < 0) { perror(commands[i].infile); _exit(EXIT_FAILURE); }
                dup2(fd_in, STDIN_FILENO);
                close(fd_in);
            }
            if (i > 0) { // Connect to previous pipe
                dup2(pipes[i-1][0], STDIN_FILENO);
            }
            if (i == num_commands - 1 && commands[i].outfile) { // Last command output
                int fd_out = open(commands[i].outfile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
                if (fd_out < 0) { perror(commands[i].outfile); _exit(EXIT_FAILURE); }
                dup2(fd_out, STDOUT_FILENO);
                close(fd_out);
            }
            if (i < num_commands - 1) { // Connect to next pipe
                 dup2(pipes[i][1], STDOUT_FILENO);
            }

            // Close all pipe file descriptors in the child.
            for (int j = 0; j < num_commands - 1; ++j) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }

            // Execute the command.
            execvp(commands[i].argv[0], commands[i].argv.data());

            // execvp only returns on error.
            fprintf(stderr, "ERROR: Command not found: %s\n", commands[i].argv[0]);
            _exit(EXIT_FAILURE);
        }
    }

    // --- Parent Process ---
    // Close all pipe file descriptors in the parent.
    for (int i = 0; i < num_commands - 1; ++i) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }

    // If it's a foreground job, wait for all child processes to complete.
    if (!background) {
        for (int i = 0; i < num_commands; ++i) {
            waitpid(pids[i], NULL, 0);
        }
    }
}