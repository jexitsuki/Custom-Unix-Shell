#include <stdio.h> 
#include <string.h> 
#include <unistd.h> // Required for getcwd(), chdir()
#include <sys/wait.h> // Required for wait()
#include <stdlib.h> // Required for exit()
#include <sys/stat.h> // Required for stat()
#include <fcntl.h> // Required for open()

// Global variables for background process tracking
// So, they can be accessd by all functions
// We need to keep trak of them so we can clean them up later
pid_t background_pids[100]; // Array to storebackground process PIDs
int background_count = 0; // Number of background process

char* path_function(char* program_name);
int pipe_detection(char* tokens[], int token_count);
void split_commands(char* tokens[], int token_count, char* commands[][64], int* command_count); 
void pipeline_function(char* commands[][64], int command_count, int is_background);
void cleanup_function();

int main(){
    char input[1024];
    char* tokens[64];
    int token_count;

    // This while loop is the core of the shell
    while(1){ // Infinite loop - shell keeps runnnig until exit
        
        // Clean up completed background jobs
        cleanup_function();

        printf("myshell$ ");
        fflush(stdout); // Ensure prompt is displayed immediately
        
        // Read input with line continuation support
        char line[1024];
        char full_input[2048] = "";
        int is_continuation = 0;
        
        do {
            if (fgets(line, sizeof(line), stdin) == NULL) {
                break; // Handle EOF
            }
            
            // Remove trailing newline
            line[strcspn(line, "\n")] = 0;
            
            // Check for line continuation
            int len = strlen(line);
            if (len > 0 && line[len-1] == '\\') {
                // Remove the backslash and add to full input
                line[len-1] = ' ';
                strcat(full_input, line);
                is_continuation = 1;
                printf("> ");
                fflush(stdout);
            } else {
                // No continuation, add this line and finish
                strcat(full_input, line);
                is_continuation = 0;
            }
        } while (is_continuation);
        
        // Copy the complete input
        strcpy(input, full_input);

        //Token Parsing
        token_count = 0;
        char* token = strtok(input, " \n"); // Split by space and newline
        while(token != NULL){
            tokens[token_count++] = token; // Store
            token = strtok(NULL, " \n"); // Get the next word
        }

        // Check if last token is & (background process)
        int is_background = 0;
        if(token_count > 0 && strcmp(tokens[token_count-1], "&") == 0){
            is_background = 1; 
            token_count--; // Remove '&' from command
            tokens[token_count] = NULL; // Update end marker
        }

        tokens[token_count] = NULL; // Mark end of array
        // Now tokens[0] contains a command name

        // Empty Input Handling: if user just press Enter
        if(token_count == 0){
            continue; //Skips all remaining code in the cuurent loop iteration
        }

        // 1) Exit Command
        if(strcmp(tokens[0], "exit") == 0){ // Compare two strings, return 0 if they are equal.
            printf("Goodbye!\n");
            break;
        }
        // 2) Help Command
        else if(strcmp(tokens[0], "help") == 0){
            printf("Available commands:\n");
            printf(" help - Show this help message\n");
            printf(" exit - Exit the shell\n");
            printf(" pwd  - Print current working directory\n");
            printf(" cd   - Change directory\n");
            printf(" wait - Wait for all background jobs to complete\n");
        }
        // 3) pwd Command
        else if(strcmp(tokens[0], "pwd") == 0){
            char cwd[1024]; // Character array to store the current working directory path

            //Get cuurent directry
            if(getcwd(cwd, sizeof(cwd)) != NULL){ // success case
                printf("%s\n", cwd);
            } else { // error case
                perror("getcwd failed"); // print "my error message: System Error Message"
            }
        }
        // 4) cd Command
        else if(strcmp(tokens[0], "cd") == 0){
            if(token_count < 2){
                printf("cd: missing argument\n"); //Count1: cd //Count2: the first argument
            }else{
                if(chdir(tokens[1]) != 0){ // -1 on error case
                    perror("cd faild");
                } // 0 on success case -> change directry and print nothing
            }
        }
        // 5) wait Command
        else if(strcmp(tokens[0], "wait") == 0){
            // Wait for all background processes
            for(int i = 0; i < background_count; i++){
                waitpid(background_pids[i], NULL, 0);
            }
            background_count = 0; // Reset counter
            printf("All background jobs completed\n");
        }
        else{
            //printf("Command not found: %s\n", tokens[0]); //delivable01 <- I delete this for delivable02

            // Check if command has pipes
            if(pipe_detection(tokens, token_count)){
                // Handle pipeline excution
                char* commands[64][64];
                int command_count;
                split_commands(tokens, token_count, commands, &command_count);
                pipeline_function(commands, command_count, is_background);
                continue;
            }else{
                // handlesingle command with possible redirection
                // A) Resolve program path
                char* resolved_path = path_function(tokens[0]);
                if(resolved_path == NULL){
                    printf("Command not found: %s\n", tokens[0]);
                    continue;
                }

            // B) Redirection 
            // Parse for redirection
            char* input_file = NULL;
            char* output_file = NULL;
            int input_redirect = 0;
            int output_redirect = 0;

            // Find redirection operators
            for (int i = 0; i < token_count; i++){
                if(strcmp(tokens[i], "<") == 0){
                    input_redirect = 1;
                    if(i + 1 < token_count){ //[Not Clear]
                        input_file = tokens[i + 1];
                    }
                }else if(strcmp(tokens[i], ">") == 0){
                    output_redirect = 1;
                    if(i + 1 < token_count){ //[Not Clear]
                        output_file = tokens[i + 1];
                    }
                }
            }

            // Remove redirection tokens from command
            int cmd_token_count = 0;
            char* cmd_tokens[64];

            for(int i = 0; i < token_count; i++){
                if(strcmp(tokens[i], "<") != 0 &&
                   strcmp(tokens[i], ">") != 0 &&
                   (i == 0 || strcmp(tokens[i-1], "<") != 0) &&
                   (i == 0 || strcmp(tokens[i-1], ">") != 0)) {
                    cmd_tokens[cmd_token_count++] = tokens[i];
                   }
            }
            cmd_tokens[cmd_token_count] = NULL;

            // Replace first token with resolved path
            cmd_tokens[0] = resolved_path;

            // Replace first token with resolves path <-- only for A)
            // tokens[0] = resolved_path;  <-- delete because of Redirection

            // C) External prigram excution
            // Without fork(): My shell would disappear forever after running any external program
            pid_t pid = fork(); // parent and child are created

            // Child Process: Run the external program
            if(pid == 0){
                // Handle input redirection
                if (input_redirect && input_file){
                    int fd = open(input_file, O_RDONLY); // Open
                    if (fd == -1){ // error case
                        perror("open input file failed");
                        exit(1);
                    }
                    dup2(fd, STDIN_FILENO);
                    close(fd);
                }

                // Handle output redirection
                if(output_redirect && output_file){
                    int fd = open(output_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
                    if(fd == -1){
                        perror("open output file failed");
                        exit(1);
                    }
                    dup2(fd, STDOUT_FILENO);
                    close(fd);
                }
                
                // One part of C)
                execv(cmd_tokens[0], cmd_tokens); // replace current process with new program
                perror("execv failed"); // error message if execv fails
                exit(1); // terminate child if execv fails
            }
            // Parent Process: Keep the shell running
            else if(pid > 0){
                /* This was for delivable 03
                int status;
                wait(&status); // Wait for child to complete // Stores child's exit status
                free(resolved_path); // Free allocated memory (Resolve program path section)
                */

               // The folowing if else block was added in deleverble 04
               if(is_background){
                    // Don't wait - add to background list
                    background_pids[background_count++] = pid;
                    printf("Background job started with PID %d\n", pid);
               }else{
                    // Wait for foreground list
                    int status;
                    wait(&status);
               }
                free(resolved_path);
            }
            // Error Handling
            else{
                perror("fork failed");
                free(resolved_path);
            }
        }
    }
}
    return 0;
}

char* path_function(char* program_name){
    // if prigram_name contains '/', treat as full path
    if(strchr(program_name, '/') != NULL){
        return strdup(program_name); // duplicate string
    }

    // Get path environment variable
    char* environment_path = getenv("PATH");  // [Not Clear]
    if(environment_path == NULL){
        return NULL;
    }

    // Parse PATH directories
    char* path_copy = strdup(environment_path);
    char* directories = strtok(path_copy, ":"); // tokenize the string

    while (directories != NULL){
        // Create full path: directry + "/" + program_name
        char full_path[1024];
        snprintf(full_path, sizeof(full_path), "%s/%s", directories, program_name);

        // Check if file exists and is excutable [Not Clear]
        struct stat file_stat;
        if(stat(full_path, &file_stat) == 0 && S_ISREG(file_stat.st_mode) && (file_stat.st_mode & S_IXUSR)){

            free(path_copy);
            return strdup(full_path);
        }

        directories = strtok(NULL, ":");
    }

    free(path_copy);
    return NULL; // Program not found
}

// Function to Detect Pipe Operators in Commands
int pipe_detection(char* tokens[], int token_count){
    for(int i = 0; i < token_count; i++){
        if(strcmp(tokens[i], "|") == 0){
            return 1; // Found a pipe operator 
        }
    }
    return 0; // No pipe operators found
}

// Function to Split Commands by Pipe Operators
void split_commands(char* tokens[], int token_count, char* commands[][64], int* command_count){
    int command_index = 0; // which command we are bulding
    int token_index = 0; // which token within that command

    for(int i = 0; i < token_count; i++){
        if(strcmp(tokens[i], "|") == 0){ // Find a pipe -> finish curret command
            commands[command_index][token_index] = NULL; // Mark end of command
            command_index++; // Move to next command
            token_index = 0; // Reset token index
        }else{ // Add to cuurent command
            commands[command_index][token_index++] = tokens[i];
        }
    }

    // Set the last command
    commands[command_index][token_index] = NULL;
    *command_count = command_index + 1;

    // Example: ls -l | grep txt | wc -l
    // Command 0: ["ls", "-l", NULL]
    // Command 1: ["grep", "txt", NULL]
    // Command 2: ["wc", "-l", NULL]
    // command_count -> 3
}

// Function to Excute a pipeline of commands
void pipeline_function(char* commands[][64], int command_count, int is_background){
    int pipes[command_count - 1][2]; // Array of pipes

    // Create all pipes
    for(int i = 0; i < command_count - 1; i++){
        if (pipe(pipes[i]) == -1){ // Error Case
            perror("pipe failed"); // Error Message
            return;
        }
    }

    // Fork process for each command
    for(int i = 0; i < command_count; i++){
        pid_t pid = fork();

        if(pid == 0){ // Child process
            // Connect to previous pipe (input)
            if(i > 0){
                dup2(pipes[i-1][0], STDIN_FILENO);
            }

            // Connect to next pipe (output)
            if(i < command_count - 1){
                dup2(pipes[i][1], STDOUT_FILENO);
            }

            // Close all pipe file descriptors
            for(int j = 0; j < command_count - 1; j++){
                close(pipes[j][0]);
                close(pipes[j][1]);
            }

            // Resolve path for the command
            char* resolved_path = path_function(commands[i][0]);
            if(resolved_path == NULL){
                printf("Command not found: %s\n", commands[i][0]);
                exit(1);
            }

            // Replace first token with resolved path
            commands[i][0] = resolved_path;

            // Excute command
            execv(commands[i][0], commands[i]);
            perror("execv failed");
            exit(1);
        }else if(pid > 0){ // Parent process
            // Parent continues to next iteration
        }else{ // Error Case
            perror("fork faild");
            return;
        }
        
    }

    //Parent: close all pipe file descriptors
    for(int i = 0; i < command_count -1; i++){
        close(pipes[i][0]);
        close(pipes[i][1]);
    }

    // Wait for all child process
    /*
    for(int i = 0; i < command_count; i++){
        wait(NULL);
    }
    */

    // Update for the above: deliverble 04
    if(is_background){
        //Dont wait for background pipline
        printf("Background pipeline started\n");
    }else{
        //Wait for all child process
        for(int i = 0; i < command_count; i++){
            wait(NULL);
        }
    }
}

// Function to clean up completed background process
void cleanup_function(){
    for(int i = 0; i < background_count; i++){
        if(waitpid(background_pids[i], NULL, WNOHANG) > 0){
            // Process completed, remove from list
            for(int j = i; j < background_count - 1; j++){
                background_pids[j] = background_pids[j+1];
            }
            background_count--;
            i--; // check same index again
        }
    }
    // Flush any pending output after cleanup
    fflush(stdout);
}
