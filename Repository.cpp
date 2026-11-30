#include "Repository.h"
#include <algorithm>
#include <ctime>
#include <iostream>

// --- UserConfig ---

UserConfig* UserConfig::instance = nullptr;

UserConfig* UserConfig::get_instance() {
    if (instance == nullptr) {
        instance = new UserConfig();
    }
    return instance;
}

void UserConfig::destroy_instance() {
    delete instance;
    instance = nullptr;
}

void UserConfig::set_username(const std::string& name) {
    if (name.empty())
        throw GitException("Invalid user.name");
    username = name;
}

void UserConfig::set_email(const std::string& mail) {
    if (mail.empty())
        throw GitException("Invalid user.email");
    email = mail;
}

// --- Commit ---

Commit::Commit(int cid,
               int p1,
               int p2,
               const std::string& msg,
               const std::string& a_name,
               const std::string& a_email,
               const std::vector<FileEntry>& snap)
    : id(cid),
      parent1_id(p1),
      parent2_id(p2),
      message(msg),
      author_name(a_name),
      author_email(a_email),
      snapshot(snap) {
    std::time_t now = std::time(nullptr);
    std::tm* local_tm = std::localtime(&now);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", local_tm);
    timestamp = std::string(buf);
    std::sort(snapshot.begin(), snapshot.end());
}

// --- Repository ---

Repository::Repository(Folder* root_dir)
    : repo_root(root_dir),
      next_commit_id(1),
      current_branch("main"),
      is_detached(false),
      detached_commit_id(-1),
      is_merging(false),
      merge_target_commit_id(-1) {
    branches.push_back(Branch("main", -1));
}

Repository::~Repository() {
    for (size_t i = 0; i < commits.size(); ++i) {
        delete commits[i];
    }
    commits.clear();
}
int Repository::get_head_commit_id() const {
    if (is_detached)
        return detached_commit_id;
    int idx = find_branch_index(current_branch);
    if (idx == -1)
        return -1;
    return branches[idx].get_commit_id();
}

const Commit* Repository::find_commit(int id) const {
    for (size_t i = 0; i < commits.size(); ++i) {
        if (commits[i]->get_id() == id)
            return commits[i];
    }
    return nullptr;
}

std::vector<FileEntry> Repository::get_head_snapshot() const {
    int hid = get_head_commit_id();
    if (hid == -1)
        return std::vector<FileEntry>();
    const Commit* c = find_commit(hid);
    if (c == nullptr)
        return std::vector<FileEntry>();
    return c->get_snapshot();
}

int Repository::find_branch_index(const std::string& name) const {
    for (size_t i = 0; i < branches.size(); ++i) {
        if (branches[i].get_name() == name)
            return static_cast<int>(i);
    }
    return -1;
}

int Repository::find_entry_index(const std::vector<FileEntry>& list,
                                 const std::string& path) const {
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].get_path() == path)
            return static_cast<int>(i);
    }
    return -1;
}

bool Repository::resolve_conflict_path(const std::string& path) {
    for (size_t i = 0; i < unresolved_conflicts.size(); ++i) {
        if (unresolved_conflicts[i] == path) {
            unresolved_conflicts.erase(unresolved_conflicts.begin() + i);
            return true;
        }
    }
    return false;
}

bool Repository::is_path_under_prefix(const std::string& path, const std::string& prefix) const {
    return prefix.empty() ||
           path == prefix ||
           path.find(prefix + "/") == 0;
}

void Repository::add(FileSystem& fs, const std::string& target) {
    if (target == ".") {
        Folder* curr = fs.get_current_dir();
        std::string dir_prefix = fs.get_relative_path(repo_root, curr);
        std::vector<FileEntry> ws_files = fs.get_all_files_under(repo_root);

        for (size_t i = 0; i < ws_files.size(); ++i) {
            if (!is_path_under_prefix(ws_files[i].get_path(), dir_prefix))
                continue;

            int s_idx = find_entry_index(staging, ws_files[i].get_path());
            if (s_idx == -1) {
                staging.push_back(ws_files[i]);
            } else {
                staging[s_idx].set_lines(ws_files[i].get_lines());
            }
            if (is_merging)
                resolve_conflict_path(ws_files[i].get_path());
        }

        for (int i = static_cast<int>(staging.size()) - 1; i >= 0; --i) {
            if (!is_path_under_prefix(staging[i].get_path(), dir_prefix))
                continue;

            if (find_entry_index(ws_files, staging[i].get_path()) == -1) {
                std::string removed_path = staging[i].get_path();
                staging.erase(staging.begin() + i);
                if (is_merging)
                    resolve_conflict_path(removed_path);
            }
        }

        if (is_merging) {
            for (int i = static_cast<int>(unresolved_conflicts.size()) - 1; i >= 0; --i) {
                const std::string& c_path = unresolved_conflicts[i];
                if (!is_path_under_prefix(c_path, dir_prefix))
                    continue;
                if (find_entry_index(ws_files, c_path) == -1) {
                    unresolved_conflicts.erase(unresolved_conflicts.begin() + i);
                }
            }
        }

        std::sort(staging.begin(), staging.end());
        return;
    }

    if (!is_valid_identifier(target))
        throw GitException("fatal: pathspec '" + target + "' did not match any files");

    if (fs.get_current_dir()->has_subfolder(target))
        throw GitException("fatal: '" + target + "' is a directory (use 'git add .')");

    std::string rel_path = fs.get_relative_path(repo_root, fs.get_current_dir(), target);
    const File* ws_file = fs.get_file_in_current(target);
    int s_idx = find_entry_index(staging, rel_path);

    if (ws_file != nullptr) {
        if (s_idx == -1) {
            staging.push_back(FileEntry(rel_path, ws_file->get_lines()));
        } else {
            staging[s_idx].set_lines(ws_file->get_lines());
        }
        std::sort(staging.begin(), staging.end());
        if (is_merging)
            resolve_conflict_path(rel_path);
    } else if (s_idx != -1) {
        staging.erase(staging.begin() + s_idx);
        if (is_merging)
            resolve_conflict_path(rel_path);
    } else if (is_merging && resolve_conflict_path(rel_path)) {
        // Conflict resolved by staging deletion of the file
    } else {
        throw GitException("fatal: pathspec '" + target + "' did not match any files");
    }
}

void Repository::reset(FileSystem& fs, const std::string& file_name) {
    if (!is_valid_identifier(file_name))
        throw GitException("fatal: pathspec '" + file_name + "' did not match any files");

    std::string rel_path = fs.get_relative_path(repo_root, fs.get_current_dir(), file_name);
    std::vector<FileEntry> head_snap = get_head_snapshot();

    int c_idx = find_entry_index(head_snap, rel_path);
    int s_idx = find_entry_index(staging, rel_path);
    const File* ws_file = fs.get_file_in_current(file_name);

    if (c_idx == -1 && s_idx == -1 && ws_file == nullptr)
        throw GitException("fatal: pathspec '" + file_name + "' did not match any files");

    if (c_idx != -1) {
        if (s_idx != -1) {
            staging[s_idx].set_lines(head_snap[c_idx].get_lines());
        } else {
            staging.push_back(head_snap[c_idx]);
            std::sort(staging.begin(), staging.end());
        }
    } else {
        if (s_idx != -1) {
            staging.erase(staging.begin() + s_idx);
        }
    }
}

void Repository::commit(const FileSystem& fs, const std::string& message) {
    if (is_detached)
        throw GitException("fatal: cannot commit in detached HEAD state");

    UserConfig* cfg = UserConfig::get_instance();
    if (!cfg->is_configured())
        throw GitException("fatal: author identity unknown (configure user.name and user.email)");

    if (message.empty())
        throw GitException("fatal: commit message cannot be empty");

    std::sort(staging.begin(), staging.end());
    std::vector<FileEntry> head_snap = get_head_snapshot();
    std::vector<FileEntry> ws_files = fs.get_all_files_under(repo_root);

    if (is_merging) {
        if (!unresolved_conflicts.empty())
            throw GitException("error: Committing is not possible because you have unmerged files.");

        int head_id = get_head_commit_id();
        Commit* merge_commit = new Commit(next_commit_id++,
                                          head_id,
                                          merge_target_commit_id,
                                          message,
                                          cfg->get_username(),
                                          cfg->get_email(),
                                          staging);
        commits.push_back(merge_commit);

        int b_idx = find_branch_index(current_branch);
        branches[b_idx].set_commit_id(merge_commit->get_id());
        is_merging = false;
        merge_target_commit_id = -1;

        std::cout << "[" << current_branch << " " << merge_commit->get_id()
                  << "] " << message << '\n';
        return;
    }

    if (staging == head_snap) {
        bool has_mod_or_untracked = false;
        for (size_t i = 0; i < staging.size(); ++i) {
            int w_idx = find_entry_index(ws_files, staging[i].get_path());
            if (w_idx == -1 || ws_files[w_idx].get_lines() != staging[i].get_lines()) {
                has_mod_or_untracked = true;
                break;
            }
        }
        if (!has_mod_or_untracked) {
            for (size_t i = 0; i < ws_files.size(); ++i) {
                if (find_entry_index(staging, ws_files[i].get_path()) == -1) {
                    has_mod_or_untracked = true;
                    break;
                }
            }
        }

        if (has_mod_or_untracked)
            std::cout << "no changes added to commit\n";
        else
            std::cout << "nothing to commit, working tree clean\n";
        return;
    }

    int parent_id = get_head_commit_id();
    Commit* new_commit = new Commit(next_commit_id++,
                                    parent_id,
                                    -1,
                                    message,
                                    cfg->get_username(),
                                    cfg->get_email(),
                                    staging);
    commits.push_back(new_commit);

    int b_idx = find_branch_index(current_branch);
    branches[b_idx].set_commit_id(new_commit->get_id());

    std::cout << "[" << current_branch << " " << new_commit->get_id()
              << "] " << message << '\n';
}

void Repository::status(const FileSystem& fs) const {
    if (is_detached)
        std::cout << "HEAD detached at " << detached_commit_id << '\n';
    else
        std::cout << "On branch " << current_branch << '\n';

    std::vector<FileEntry> head_snap = get_head_snapshot();
    std::vector<FileEntry> ws_files = fs.get_all_files_under(repo_root);
    std::vector<FileEntry> sorted_staging = staging;
    std::sort(sorted_staging.begin(), sorted_staging.end());

    std::vector<std::string> sorted_conflicts = unresolved_conflicts;
    std::sort(sorted_conflicts.begin(), sorted_conflicts.end());

    // 1. Staged changes
    std::vector<std::string> staged_lines;
    for (size_t i = 0; i < sorted_staging.size(); ++i) {
        int h_idx = find_entry_index(head_snap, sorted_staging[i].get_path());
        if (h_idx == -1) {
            staged_lines.push_back("new file: " + sorted_staging[i].get_path());
        } else if (head_snap[h_idx].get_lines() != sorted_staging[i].get_lines()) {
            staged_lines.push_back("modified: " + sorted_staging[i].get_path());
        }
    }
    for (size_t i = 0; i < head_snap.size(); ++i) {
        if (find_entry_index(sorted_staging, head_snap[i].get_path()) == -1) {
            staged_lines.push_back("deleted: " + head_snap[i].get_path());
        }
    }
    for (size_t i = 0; i < staged_lines.size(); ++i) {
        for (size_t j = i + 1; j < staged_lines.size(); ++j) {
            std::string p1 = staged_lines[i].substr(staged_lines[i].find(": ") + 2);
            std::string p2 = staged_lines[j].substr(staged_lines[j].find(": ") + 2);
            if (p2 < p1)
                std::swap(staged_lines[i], staged_lines[j]);
        }
    }

    // 2. Modified (not staged)
    std::vector<std::string> unstaged_lines;
    for (size_t i = 0; i < sorted_staging.size(); ++i) {
        int w_idx = find_entry_index(ws_files, sorted_staging[i].get_path());
        if (w_idx == -1) {
            unstaged_lines.push_back("deleted: " + sorted_staging[i].get_path());
        } else if (ws_files[w_idx].get_lines() != sorted_staging[i].get_lines()) {
            unstaged_lines.push_back("modified: " + sorted_staging[i].get_path());
        }
    }

    // 3. Untracked files
    std::vector<std::string> untracked_lines;
    for (size_t i = 0; i < ws_files.size(); ++i) {
        if (find_entry_index(sorted_staging, ws_files[i].get_path()) == -1) {
            untracked_lines.push_back(ws_files[i].get_path());
        }
    }

    if (sorted_conflicts.empty() && staged_lines.empty() &&
        unstaged_lines.empty() && untracked_lines.empty()) {
        if (is_merging)
            std::cout << "All conflicts fixed but you are still merging.\n";
        else
            std::cout << "nothing to commit, working tree clean\n";
        return;
    }

    if (!sorted_conflicts.empty()) {
        std::cout << "\nUnmerged paths:\n";
        for (size_t i = 0; i < sorted_conflicts.size(); ++i)
            std::cout << "  conflict: " << sorted_conflicts[i] << '\n';
    }
    if (!staged_lines.empty()) {
        std::cout << "\nStaged changes:\n";
        for (size_t i = 0; i < staged_lines.size(); ++i)
            std::cout << "  " << staged_lines[i] << '\n';
    }
    if (!unstaged_lines.empty()) {
        std::cout << "\nModified (not staged):\n";
        for (size_t i = 0; i < unstaged_lines.size(); ++i)
            std::cout << "  " << unstaged_lines[i] << '\n';
    }
    if (!untracked_lines.empty()) {
        std::cout << "\nUntracked files:\n";
        for (size_t i = 0; i < untracked_lines.size(); ++i)
            std::cout << "  " << untracked_lines[i] << '\n';
    }
}

std::vector<int> Repository::collect_ancestors(int start_id) const {
    std::vector<int> ancestors;
    if (start_id == -1)
        return ancestors;

    std::vector<int> queue;
    queue.push_back(start_id);

    while (!queue.empty()) {
        int curr = queue.front();
        queue.erase(queue.begin());

        if (std::find(ancestors.begin(), ancestors.end(), curr) != ancestors.end())
            continue;
        ancestors.push_back(curr);

        const Commit* c = find_commit(curr);
        if (c != nullptr) {
            if (c->get_parent1() != -1)
                queue.push_back(c->get_parent1());
            if (c->get_parent2() != -1)
                queue.push_back(c->get_parent2());
        }
    }
    return ancestors;
}

void Repository::log() const {
    int hid = get_head_commit_id();
    if (hid == -1)
        throw GitException("fatal: your current branch does not have any commits yet");

    std::vector<int> reachable_ids = collect_ancestors(hid);
    std::sort(reachable_ids.begin(), reachable_ids.end());

    for (int i = static_cast<int>(reachable_ids.size()) - 1; i >= 0; --i) {
        const Commit* c = find_commit(reachable_ids[i]);
        if (c == nullptr)
            continue;
        std::cout << "commit " << c->get_id() << '\n';
        std::cout << "Author: " << c->get_author_name()
                  << " <" << c->get_author_email() << ">\n";
        std::cout << "Date: " << c->get_timestamp() << "\n\n";
        std::cout << c->get_message() << '\n';
        if (i > 0)
            std::cout << '\n';
    }
}

// --- Branching & Phase 2 ---

void Repository::branch_list() const {
    std::vector<Branch> sorted_branches = branches;
    std::sort(sorted_branches.begin(), sorted_branches.end());

    for (size_t i = 0; i < sorted_branches.size(); ++i) {
        if (!is_detached && sorted_branches[i].get_name() == current_branch)
            std::cout << "* " << sorted_branches[i].get_name() << '\n';
        else
            std::cout << "  " << sorted_branches[i].get_name() << '\n';
    }
}

void Repository::branch_create(const std::string& branch_name) {
    int hid = get_head_commit_id();
    if (hid == -1)
        throw GitException("fatal: not a valid object name: 'HEAD' (no commits yet)");

    if (!is_valid_identifier(branch_name) || is_all_digits(branch_name))
        throw GitException("fatal: '" + branch_name + "' is not a valid branch name");

    if (find_branch_index(branch_name) != -1)
        throw GitException("fatal: a branch named '" + branch_name + "' already exists");

    branches.push_back(Branch(branch_name, hid));
}

void Repository::branch_delete(const std::string& branch_name) {
    int idx = find_branch_index(branch_name);
    if (idx == -1)
        throw GitException("error: branch '" + branch_name + "' not found");

    if (!is_detached && current_branch == branch_name)
        throw GitException("error: cannot delete branch '" + branch_name + "' checked out at HEAD");

    branches.erase(branches.begin() + idx);
}

bool Repository::has_uncommitted_changes(const FileSystem& fs) const {
    std::vector<FileEntry> head_snap = get_head_snapshot();
    std::vector<FileEntry> ws_files = fs.get_all_files_under(repo_root);
    std::vector<FileEntry> sorted_staging = staging;
    std::sort(sorted_staging.begin(), sorted_staging.end());

    if (sorted_staging != head_snap)
        return true;

    for (size_t i = 0; i < sorted_staging.size(); ++i) {
        int w_idx = find_entry_index(ws_files, sorted_staging[i].get_path());
        if (w_idx == -1 || ws_files[w_idx].get_lines() != sorted_staging[i].get_lines())
            return true;
    }
    return false;
}

void Repository::apply_snapshot_to_workspace(FileSystem& fs,
                                             const std::vector<FileEntry>& target_snap) {
    for (size_t i = 0; i < staging.size(); ++i) {
        if (find_entry_index(target_snap, staging[i].get_path()) == -1) {
            fs.delete_file_at_relative_path(repo_root, staging[i].get_path());
        }
    }
    for (size_t i = 0; i < target_snap.size(); ++i) {
        fs.write_file_at_relative_path(repo_root, target_snap[i].get_path(), target_snap[i].get_lines());
    }
    staging = target_snap;
    std::sort(staging.begin(), staging.end());
}

void Repository::checkout(FileSystem& fs, const std::string& target) {
    if (is_merging)
        throw GitException("error: you have unmerged files; cannot checkout");
    int b_idx = find_branch_index(target);
    bool target_is_branch = (b_idx != -1);
    int target_commit_id = -1;

    if (target_is_branch) {
        if (!is_detached && current_branch == target) {
            std::cout << "Already on '" << target << "'\n";
            return;
        }
        target_commit_id = branches[b_idx].get_commit_id();
    } else if (is_all_digits(target)) {
        int cid = -1;
        try {
            cid = std::stoi(target);
        } catch (...) {
            throw GitException("error: pathspec '" + target + "' did not match any commit");
        }
        if (find_commit(cid) == nullptr)
            throw GitException("error: pathspec '" + target + "' did not match any commit");
        target_commit_id = cid;
    } else {
        throw GitException("error: pathspec '" + target + "' did not match any branch or commit");
    }

    if (has_uncommitted_changes(fs))
        throw GitException("error: your local changes would be overwritten by checkout; commit or reset them first");

    std::vector<FileEntry> target_snap;
    if (target_commit_id != -1) {
        const Commit* tc = find_commit(target_commit_id);
        if (tc != nullptr)
            target_snap = tc->get_snapshot();
    }

    std::vector<FileEntry> ws_files = fs.get_all_files_under(repo_root);
    for (size_t i = 0; i < ws_files.size(); ++i) {
        bool is_untracked = (find_entry_index(staging, ws_files[i].get_path()) == -1);
        if (is_untracked && find_entry_index(target_snap, ws_files[i].get_path()) != -1) {
            throw GitException("error: untracked working tree file '" + ws_files[i].get_path() +
                               "' would be overwritten by checkout");
        }
    }

    apply_snapshot_to_workspace(fs, target_snap);

    if (target_is_branch) {
        current_branch = target;
        is_detached = false;
        detached_commit_id = -1;
    } else {
        is_detached = true;
        detached_commit_id = target_commit_id;
    }
}

void Repository::diff(const FileSystem& fs, const std::string& file_name) const {
    if (!is_valid_identifier(file_name))
        throw GitException("fatal: '" + file_name + "' does not exist");

    const File* ws_file = fs.get_file_in_current(file_name);
    if (ws_file == nullptr)
        throw GitException("fatal: '" + file_name + "' does not exist in working directory");

    std::string rel_path = fs.get_relative_path(repo_root, fs.get_current_dir(), file_name);
    int s_idx = find_entry_index(staging, rel_path);
    if (s_idx == -1)
        throw GitException("fatal: '" + file_name + "' is untracked (not in staging area)");

    const std::vector<std::string>& old_lines = staging[s_idx].get_lines();
    const std::vector<std::string>& new_lines = ws_file->get_lines();

    size_t max_len = (old_lines.size() > new_lines.size())
                         ? old_lines.size()
                         : new_lines.size();

    for (size_t i = 0; i < max_len; ++i) {
        bool has_old = (i < old_lines.size());
        bool has_new = (i < new_lines.size());

        if (has_old && has_new) {
            if (old_lines[i] != new_lines[i]) {
                std::cout << "Line " << (i + 1) << ":\n";
                std::cout << "- " << old_lines[i] << '\n';
                std::cout << "+ " << new_lines[i] << '\n';
            }
        } else if (has_old) {
            std::cout << "Line " << (i + 1) << ":\n";
            std::cout << "- " << old_lines[i] << '\n';
        } else if (has_new) {
            std::cout << "Line " << (i + 1) << ":\n";
            std::cout << "+ " << new_lines[i] << '\n';
        }
    }
}

bool Repository::is_ancestor_commit(int anc_id, int desc_id) const {
    if (anc_id == -1 || desc_id == -1)
        return false;
    std::vector<int> desc_ancestors = collect_ancestors(desc_id);
    return std::find(desc_ancestors.begin(), desc_ancestors.end(), anc_id) != desc_ancestors.end();
}

int Repository::find_common_ancestor(int id1, int id2) const {
    if (id1 == -1 || id2 == -1)
        return -1;

    std::vector<int> anc1 = collect_ancestors(id1);
    std::vector<int> anc2 = collect_ancestors(id2);

    // Commit IDs increase strictly over time, so the max common ID is an LCA.
    int best_id = -1;
    for (size_t i = 0; i < anc1.size(); ++i) {
        if (std::find(anc2.begin(), anc2.end(), anc1[i]) != anc2.end()) {
            if (anc1[i] > best_id)
                best_id = anc1[i];
        }
    }
    return best_id;
}

void Repository::merge(FileSystem& fs, const std::string& branch_name) {
    if (is_merging)
        throw GitException("error: merge already in progress; resolve conflicts and commit");

    if (is_detached)
        throw GitException("fatal: cannot merge in detached HEAD state");

    int target_b_idx = find_branch_index(branch_name);
    if (target_b_idx == -1)
        throw GitException("merge: " + branch_name + " - not something we can merge");

    if (has_uncommitted_changes(fs))
        throw GitException("error: your local changes would be overwritten by merge; commit or reset first");

    int head_id = get_head_commit_id();
    int target_id = branches[target_b_idx].get_commit_id();
    if (head_id == -1 || target_id == -1)
        throw GitException("fatal: cannot merge branch with no commits");

    // Case 1: Already up to date
    if (head_id == target_id || is_ancestor_commit(target_id, head_id)) {
        std::cout << "Already up to date\n";
        return;
    }

    const Commit* target_commit = find_commit(target_id);
    std::vector<FileEntry> target_snap = target_commit->get_snapshot();
    std::vector<FileEntry> ws_files = fs.get_all_files_under(repo_root);

    // Case 2: Fast-forward
    if (is_ancestor_commit(head_id, target_id)) {
        for (size_t i = 0; i < ws_files.size(); ++i) {
            bool is_untracked = (find_entry_index(staging, ws_files[i].get_path()) == -1);
            if (is_untracked && find_entry_index(target_snap, ws_files[i].get_path()) != -1) {
                throw GitException("error: untracked working tree file '" + ws_files[i].get_path() +
                                   "' would be overwritten by merge");
            }
        }
        int curr_b_idx = find_branch_index(current_branch);
        branches[curr_b_idx].set_commit_id(target_id);
        apply_snapshot_to_workspace(fs, target_snap);
        std::cout << "Fast-forward\n";
        return;
    }

    // Case 3 & 4: Three-way merge
    UserConfig* cfg = UserConfig::get_instance();
    if (!cfg->is_configured())
        throw GitException("fatal: author identity unknown (configure user.name and user.email)");

    int lca_id = find_common_ancestor(head_id, target_id);
    std::vector<FileEntry> base_snap;
    if (lca_id != -1) {
        const Commit* lca_commit = find_commit(lca_id);
        if (lca_commit != nullptr)
            base_snap = lca_commit->get_snapshot();
    }
    std::vector<FileEntry> head_snap = get_head_snapshot();

    std::vector<std::string> all_paths;
    for (size_t i = 0; i < base_snap.size(); ++i)
        all_paths.push_back(base_snap[i].get_path());
    for (size_t i = 0; i < head_snap.size(); ++i) {
        if (std::find(all_paths.begin(), all_paths.end(), head_snap[i].get_path()) == all_paths.end())
            all_paths.push_back(head_snap[i].get_path());
    }
    for (size_t i = 0; i < target_snap.size(); ++i) {
        if (std::find(all_paths.begin(), all_paths.end(), target_snap[i].get_path()) == all_paths.end())
            all_paths.push_back(target_snap[i].get_path());
    }
    std::sort(all_paths.begin(), all_paths.end());

    std::vector<FileEntry> clean_staged_entries;
    std::vector<FileEntry> workspace_updates;
    std::vector<std::string> workspace_deletions;
    std::vector<std::string> conflict_messages;
    std::vector<std::string> conflict_paths;

    for (size_t p = 0; p < all_paths.size(); ++p) {
        const std::string& path = all_paths[p];
        int b_idx = find_entry_index(base_snap, path);
        int h_idx = find_entry_index(head_snap, path);
        int o_idx = find_entry_index(target_snap, path);

        bool in_base = (b_idx != -1);
        bool in_head = (h_idx != -1);
        bool in_other = (o_idx != -1);

        std::vector<std::string> B = in_base ? base_snap[b_idx].get_lines() : std::vector<std::string>();
        std::vector<std::string> H = in_head ? head_snap[h_idx].get_lines() : std::vector<std::string>();
        std::vector<std::string> O = in_other ? target_snap[o_idx].get_lines() : std::vector<std::string>();

        // 1. Both identical (or both deleted)
        if (in_head == in_other && (!in_head || H == O)) {
            if (in_head) {
                clean_staged_entries.push_back(FileEntry(path, H));
                workspace_updates.push_back(FileEntry(path, H));
            } else {
                workspace_deletions.push_back(path);
            }
            continue;
        }

        // 2. Unchanged in HEAD relative to base
        if (in_base && in_head && H == B) {
            if (in_other) {
                clean_staged_entries.push_back(FileEntry(path, O));
                workspace_updates.push_back(FileEntry(path, O));
            } else {
                workspace_deletions.push_back(path);
            }
            continue;
        }

        // 3. Unchanged in Target relative to base
        if (in_base && in_other && O == B) {
            if (in_head) {
                clean_staged_entries.push_back(FileEntry(path, H));
                workspace_updates.push_back(FileEntry(path, H));
            } else {
                workspace_deletions.push_back(path);
            }
            continue;
        }

        // 4. Added only in HEAD
        if (!in_base && in_head && !in_other) {
            clean_staged_entries.push_back(FileEntry(path, H));
            workspace_updates.push_back(FileEntry(path, H));
            continue;
        }

        // 5. Added only in Target
        if (!in_base && !in_head && in_other) {
            clean_staged_entries.push_back(FileEntry(path, O));
            workspace_updates.push_back(FileEntry(path, O));
            continue;
        }

        // 6. Modify/Delete conflict
        if (in_base && ((in_head && !in_other) || (!in_head && in_other))) {
            conflict_messages.push_back("CONFLICT (modify/delete): " + path);
            conflict_paths.push_back(path);
            if (in_head) {
                clean_staged_entries.push_back(FileEntry(path, H));
                workspace_updates.push_back(FileEntry(path, H));
            } else {
                workspace_updates.push_back(FileEntry(path, O));
            }
            continue;
        }

        // 7. Added in both branches with different content (add/add)
        if (!in_base && in_head && in_other) {
            size_t max_len = (H.size() > O.size()) ? H.size() : O.size();
            std::vector<std::string> merged_lines;

            for (size_t i = 0; i < max_len; ++i) {
                bool hasH = (i < H.size());
                bool hasO = (i < O.size());

                if (hasH && hasO && H[i] == O[i]) {
                    merged_lines.push_back(H[i]);
                } else {
                    merged_lines.push_back("<<<<<<< HEAD");
                    if (hasH)
                        merged_lines.push_back(H[i]);
                    merged_lines.push_back("=======");
                    if (hasO)
                        merged_lines.push_back(O[i]);
                    merged_lines.push_back(">>>>>>> " + branch_name);
                }
            }

            conflict_messages.push_back("CONFLICT (content): Merge conflict in " + path);
            conflict_paths.push_back(path);
            workspace_updates.push_back(FileEntry(path, merged_lines));
            clean_staged_entries.push_back(FileEntry(path, H));
            continue;
        }

        // 8. Modified in both branches relative to base
        size_t max_len = B.size();
        if (H.size() > max_len) max_len = H.size();
        if (O.size() > max_len) max_len = O.size();

        std::vector<std::string> merged_lines;
        bool file_conflict = false;

        for (size_t i = 0; i < max_len; ++i) {
            bool hasB = (i < B.size());
            bool hasH = (i < H.size());
            bool hasO = (i < O.size());

            std::string bLine = hasB ? B[i] : "";
            std::string hLine = hasH ? H[i] : "";
            std::string oLine = hasO ? O[i] : "";

            if (hasH == hasO && (!hasH || hLine == oLine)) {
                if (hasH)
                    merged_lines.push_back(hLine);
            } else if (hasH == hasB && (!hasH || hLine == bLine)) {
                if (hasO)
                    merged_lines.push_back(oLine);
            } else if (hasO == hasB && (!hasO || oLine == bLine)) {
                if (hasH)
                    merged_lines.push_back(hLine);
            } else {
                file_conflict = true;
                merged_lines.push_back("<<<<<<< HEAD");
                if (hasH)
                    merged_lines.push_back(hLine);
                merged_lines.push_back("=======");
                if (hasO)
                    merged_lines.push_back(oLine);
                merged_lines.push_back(">>>>>>> " + branch_name);
            }
        }

        if (file_conflict) {
            conflict_messages.push_back("CONFLICT (content): Merge conflict in " + path);
            conflict_paths.push_back(path);
            workspace_updates.push_back(FileEntry(path, merged_lines));
            clean_staged_entries.push_back(FileEntry(path, H));
        } else {
            clean_staged_entries.push_back(FileEntry(path, merged_lines));
            workspace_updates.push_back(FileEntry(path, merged_lines));
        }
    }

    // Atomic check: prevent overwriting or deleting untracked files
    for (size_t i = 0; i < ws_files.size(); ++i) {
        const std::string& w_path = ws_files[i].get_path();
        bool is_untracked = (find_entry_index(staging, w_path) == -1);
        if (!is_untracked)
            continue;

        bool touched = (find_entry_index(workspace_updates, w_path) != -1) ||
                       (std::find(workspace_deletions.begin(), workspace_deletions.end(), w_path) !=
                        workspace_deletions.end());
        if (touched) {
            throw GitException("error: untracked working tree file '" + w_path +
                               "' would be overwritten by merge");
        }
    }

    for (size_t i = 0; i < workspace_deletions.size(); ++i) {
        fs.delete_file_at_relative_path(repo_root, workspace_deletions[i]);
    }
    for (size_t i = 0; i < workspace_updates.size(); ++i) {
        fs.write_file_at_relative_path(repo_root,
                                       workspace_updates[i].get_path(),
                                       workspace_updates[i].get_lines());
    }

    staging = clean_staged_entries;
    std::sort(staging.begin(), staging.end());

    if (!conflict_paths.empty()) {
        is_merging = true;
        merge_target_commit_id = target_id;
        unresolved_conflicts = conflict_paths;

        for (size_t i = 0; i < conflict_messages.size(); ++i) {
            std::cout << conflict_messages[i] << '\n';
        }
        std::cout << "Automatic merge failed; fix conflicts and then commit the result.\n";
        return;
    }

    std::string default_msg = "Merge branch '" + branch_name + "' into " + current_branch;
    Commit* merge_commit = new Commit(next_commit_id++,
                                      head_id,
                                      target_id,
                                      default_msg,
                                      cfg->get_username(),
                                      cfg->get_email(),
                                      staging);
    commits.push_back(merge_commit);

    int curr_b_idx = find_branch_index(current_branch);
    branches[curr_b_idx].set_commit_id(merge_commit->get_id());

    std::cout << "[" << current_branch << " " << merge_commit->get_id()
              << "] " << default_msg << '\n';
}

// --- RepoManager ---

RepoManager::RepoManager() {}

RepoManager::~RepoManager() {
    for (size_t i = 0; i < repos.size(); ++i) {
        delete repos[i];
    }
    repos.clear();
}

void RepoManager::init(FileSystem& fs) {
    Folder* curr = fs.get_current_dir();
    for (size_t i = 0; i < repos.size(); ++i) {
        Folder* existing_root = repos[i]->get_repo_root();
        if (fs.is_ancestor_or_same(existing_root, curr) ||
            fs.is_ancestor_or_same(curr, existing_root)) {
            throw GitException("fatal: cannot initialize nested git repository");
        }
    }
    repos.push_back(new Repository(curr));
}

Repository* RepoManager::get_active_repo(const FileSystem& fs) {
    Folder* curr = fs.get_current_dir();
    for (size_t i = 0; i < repos.size(); ++i) {
        if (fs.is_ancestor_or_same(repos[i]->get_repo_root(), curr))
            return repos[i];
    }
    throw GitException("fatal: not a git repository");
}

const Repository* RepoManager::get_active_repo(const FileSystem& fs) const {
    Folder* curr = fs.get_current_dir();
    for (size_t i = 0; i < repos.size(); ++i) {
        if (fs.is_ancestor_or_same(repos[i]->get_repo_root(), curr))
            return repos[i];
    }
    throw GitException("fatal: not a git repository");
}