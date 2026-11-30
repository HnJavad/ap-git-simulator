#ifndef REPOSITORY_H
#define REPOSITORY_H

#include <string>
#include <vector>
#include "GitException.h"
#include "FileSystem.h"

class UserConfig {
public:
    static UserConfig* get_instance();
    static void destroy_instance();

    void set_username(const std::string& name);
    void set_email(const std::string& mail);

    std::string get_username() const { return username; }
    std::string get_email() const { return email; }
    bool is_configured() const { return !username.empty() && !email.empty(); }

private:
    UserConfig() {}
    std::string username;
    std::string email;
    static UserConfig* instance;
};

class Commit {
public:
    Commit(int cid,
           int p1,
           int p2,
           const std::string& msg,
           const std::string& a_name,
           const std::string& a_email,
           const std::vector<FileEntry>& snap);

    int get_id() const { return id; }
    int get_parent1() const { return parent1_id; }
    int get_parent2() const { return parent2_id; }
    std::string get_message() const { return message; }
    std::string get_author_name() const { return author_name; }
    std::string get_author_email() const { return author_email; }
    std::string get_timestamp() const { return timestamp; }
    const std::vector<FileEntry>& get_snapshot() const { return snapshot; }

private:
    int id;
    int parent1_id;
    int parent2_id;
    std::string message;
    std::string author_name;
    std::string author_email;
    std::string timestamp;
    std::vector<FileEntry> snapshot;
};

class Branch {
public:
    Branch(const std::string& n, int cid) : name(n), commit_id(cid) {}

    const std::string& get_name() const { return name; }
    int get_commit_id() const { return commit_id; }
    void set_commit_id(int cid) { commit_id = cid; }

    bool operator<(const Branch& other) const { return name < other.name; }

private:
    std::string name;
    int commit_id;
};

class Repository {
public:
    Repository(Folder* root_dir);
    ~Repository();

    Folder* get_repo_root() const { return repo_root; }
    void add(FileSystem& fs, const std::string& target);
    void reset(FileSystem& fs, const std::string& file_name);
    void commit(const FileSystem& fs, const std::string& message);
    void status(const FileSystem& fs) const;
    void log() const;
    void branch_list() const;
    void branch_create(const std::string& branch_name);
    void branch_delete(const std::string& branch_name);
    void checkout(FileSystem& fs, const std::string& target);
    void diff(const FileSystem& fs, const std::string& file_name) const;
    void merge(FileSystem& fs, const std::string& branch_name);

private:
    Folder* repo_root;
    int next_commit_id;
    std::vector<Commit*> commits;
    std::vector<Branch> branches;
    std::string current_branch;
    bool is_detached;
    int detached_commit_id;
    std::vector<FileEntry> staging;
    bool is_merging;
    int merge_target_commit_id;
    std::vector<std::string> unresolved_conflicts;
    
    int get_head_commit_id() const;
    const Commit* find_commit(int id) const;
    std::vector<FileEntry> get_head_snapshot() const;
    int find_branch_index(const std::string& name) const;
    int find_entry_index(const std::vector<FileEntry>& list, const std::string& path) const;
    bool is_path_under_prefix(const std::string& path, const std::string& prefix) const;
    bool has_uncommitted_changes(const FileSystem& fs) const;
    void apply_snapshot_to_workspace(FileSystem& fs, const std::vector<FileEntry>& target_snap);
    std::vector<int> collect_ancestors(int start_id) const;
    bool is_ancestor_commit(int anc_id, int desc_id) const;
    int find_common_ancestor(int id1, int id2) const;
    bool resolve_conflict_path(const std::string& path);
};

class RepoManager {
public:
    RepoManager();
    ~RepoManager();

    void init(FileSystem& fs);
    Repository* get_active_repo(const FileSystem& fs);
    const Repository* get_active_repo(const FileSystem& fs) const;

private:
    std::vector<Repository*> repos;
};

#endif