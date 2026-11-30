#include <iostream>
#include <string>
#include <sstream>
#include <cctype>
#include "GitException.h"
#include "FileSystem.h"
#include "Repository.h"

std::string trim_spaces(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
        ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
        --end;
    return s.substr(start, end - start);
}

std::string parse_strict_quoted(const std::string& raw, const std::string& err_msg) {
    std::string s = trim_spaces(raw);
    if (s.size() < 2 || s.front() != '"' || s.back() != '"')
        throw GitException(err_msg);
    if (s.find('"', 1) != s.size() - 1)
        throw GitException(err_msg);
    return s.substr(1, s.size() - 2);
}

std::string parse_config_value(const std::string& raw) {
    std::string s = trim_spaces(raw);
    if (s.empty())
        throw GitException("Invalid quoted string argument");
    if (s.front() == '"')
        return parse_strict_quoted(s, "Invalid quoted string argument");

    for (size_t i = 0; i < s.size(); ++i) {
        if (std::isspace(static_cast<unsigned char>(s[i])) || s[i] == '"')
            throw GitException("Invalid quoted string argument");
    }
    return s;
}

void process_command(const std::string& line,
                     FileSystem& fs,
                     RepoManager& repo_manager,
                     bool& running) {
    std::string trimmed = trim_spaces(line);
    if (trimmed.empty())
        return;

    std::stringstream ss(trimmed);
    std::string cmd;
    ss >> cmd;

    if (cmd == "exit") {
        std::string extra;
        if (ss >> extra)
            throw GitException("exit: too many arguments");
        running = false;
        return;
    }

    if (cmd == "pwd") {
        std::string extra;
        if (ss >> extra)
            throw GitException("pwd: too many arguments");
        std::cout << fs.pwd() << '\n';
        return;
    }

    if (cmd == "ls") {
        std::string extra;
        if (ss >> extra)
            throw GitException("ls: too many arguments");
        fs.ls();
        return;
    }

    if (cmd == "mkdir") {
        std::string arg, extra;
        if (!(ss >> arg) || (ss >> extra))
            throw GitException("mkdir: invalid arguments");
        fs.mkdir(arg);
        return;
    }

    if (cmd == "cd") {
        std::string arg, extra;
        if (!(ss >> arg) || (ss >> extra))
            throw GitException("cd: invalid arguments");
        fs.cd(arg);
        return;
    }

    if (cmd == "touch") {
        std::string arg, extra;
        if (!(ss >> arg) || (ss >> extra))
            throw GitException("touch: invalid arguments");
        fs.touch(arg);
        return;
    }

    if (cmd == "cat") {
        std::string arg, extra;
        if (!(ss >> arg) || (ss >> extra))
            throw GitException("cat: invalid arguments");
        fs.cat(arg);
        return;
    }

    if (cmd == "rm") {
        std::string arg, extra;
        if (!(ss >> arg) || (ss >> extra))
            throw GitException("rm: invalid arguments");
        fs.rm(arg);
        return;
    }

    if (cmd == "echo") {
        std::string rest = trim_spaces(trimmed.substr(4));
        if (rest.empty() || rest[0] != '"')
            throw GitException("echo: text must be enclosed in double quotes");

        size_t close_quote = rest.find('"', 1);
        if (close_quote == std::string::npos)
            throw GitException("echo: text must be enclosed in double quotes");

        std::string text = rest.substr(1, close_quote - 1);
        std::string after = trim_spaces(rest.substr(close_quote + 1));

        bool is_append = false;
        std::string file_part;
        if (after.size() >= 2 && after[0] == '>' && after[1] == '>') {
            is_append = true;
            file_part = trim_spaces(after.substr(2));
        } else if (!after.empty() && after[0] == '>') {
            is_append = false;
            file_part = trim_spaces(after.substr(1));
        } else {
            throw GitException("echo: expected '>' or '>>' redirection");
        }

        std::stringstream fss(file_part);
        std::string file_name, extra;
        if (!(fss >> file_name) || (fss >> extra))
            throw GitException("echo: invalid target file name");

        if (is_append)
            fs.echo_append(text, file_name);
        else
            fs.echo_overwrite(text, file_name);
        return;
    }

    if (cmd == "git") {
        std::string sub;
        if (!(ss >> sub))
            throw GitException("git: missing subcommand");

        if (sub == "config") {
            std::string key;
            if (!(ss >> key))
                throw GitException("git config: missing key");

            std::string rest;
            std::getline(ss, rest);
            std::string val = parse_config_value(rest);

            if (key == "user.name")
                UserConfig::get_instance()->set_username(val);
            else if (key == "user.email")
                UserConfig::get_instance()->set_email(val);
            else
                throw GitException("git config: unknown key '" + key + "'");
            return;
        }

        if (sub == "init") {
            std::string extra;
            if (ss >> extra)
                throw GitException("git init: too many arguments");
            repo_manager.init(fs);
            return;
        }

        if (sub == "add") {
            std::string arg, extra;
            if (!(ss >> arg) || (ss >> extra))
                throw GitException("git add: invalid arguments");
            repo_manager.get_active_repo(fs)->add(fs, arg);
            return;
        }

        if (sub == "reset") {
            std::string arg, extra;
            if (!(ss >> arg) || (ss >> extra))
                throw GitException("git reset: invalid arguments");
            repo_manager.get_active_repo(fs)->reset(fs, arg);
            return;
        }

        if (sub == "commit") {
            std::string flag;
            if (!(ss >> flag) || flag != "-m")
                throw GitException("git commit: expected -m \"<MESSAGE>\"");
            std::string rest;
            std::getline(ss, rest);
            std::string msg = parse_strict_quoted(
                rest, "git commit: message must be enclosed in double quotes");
            repo_manager.get_active_repo(fs)->commit(fs, msg);
            return;
        }

        if (sub == "status") {
            std::string extra;
            if (ss >> extra)
                throw GitException("git status: too many arguments");
            repo_manager.get_active_repo(fs)->status(fs);
            return;
        }

        if (sub == "log") {
            std::string extra;
            if (ss >> extra)
                throw GitException("git log: too many arguments");
            repo_manager.get_active_repo(fs)->log();
            return;
        }

        if (sub == "branch") {
            std::string arg1, arg2, extra;
            if (!(ss >> arg1)) {
                repo_manager.get_active_repo(fs)->branch_list();
            } else if (arg1 == "-d") {
                if (!(ss >> arg2) || (ss >> extra))
                    throw GitException("git branch -d: invalid arguments");
                repo_manager.get_active_repo(fs)->branch_delete(arg2);
            } else {
                if (ss >> extra)
                    throw GitException("git branch: too many arguments");
                repo_manager.get_active_repo(fs)->branch_create(arg1);
            }
            return;
        }

        if (sub == "checkout") {
            std::string arg, extra;
            if (!(ss >> arg) || (ss >> extra))
                throw GitException("git checkout: invalid arguments");
            repo_manager.get_active_repo(fs)->checkout(fs, arg);
            return;
        }

        if (sub == "diff") {
            std::string arg, extra;
            if (!(ss >> arg) || (ss >> extra))
                throw GitException("git diff: invalid arguments");
            repo_manager.get_active_repo(fs)->diff(fs, arg);
            return;
        }

        if (sub == "merge") {
            std::string arg, extra;
            if (!(ss >> arg) || (ss >> extra))
                throw GitException("git merge: invalid arguments");
            repo_manager.get_active_repo(fs)->merge(fs, arg);
            return;
        }

        throw GitException("git: '" + sub + "' is not a git command");
    }

    throw GitException("Unknown command: " + cmd);
}

int main() {
    FileSystem fs;
    RepoManager repo_manager;
    bool running = true;
    std::string line;

    while (running) {
        std::cout << "$ ";
        if (!std::getline(std::cin, line))
            break;

        try {
            process_command(line, fs, repo_manager, running);
        } catch (const GitException& e) {
            std::cout << e.what() << '\n';
        }
    }

    UserConfig::destroy_instance();
    return 0;
}