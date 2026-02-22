#define FUSE_USE_VERSION 30
#include <fuse.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

// ======= Tar Parsing Data Structures =======
struct header_posix_ustar
{
    char name[100];
    char mode[8];
    char uid[8];
    char gid[8];
    char size[12];
    char mtime[12];
    char checksum[8];
    char typeflag[1];
    char linkname[100];
    char magic[6];
    char version[2];
    char uname[32];
    char gname[32];
    char devmajor[8];
    char devminor[8];
    char prefix[155];
    char pad[12];
};

struct fileNode
{
    char name[256];
    struct stat st;
    long content_offset;
    char link_target[256];
    struct fileNode *children;
    struct fileNode *next;
};

struct fileNode *root = NULL;
int tar_fd = -1;

// ======= Tar Parsing Helper Functions =======
long octal_to_long(const char *octal_str, int size)
{
    long output = 0;
    while (size > 0)
    {
        // stop if hit a null terminator or space
        if (*octal_str == '\0' || *octal_str == ' ')
            break;
        // Octal (Base-8) -> shift 8 for next digit
        output = output * 8 + (*octal_str - '0');
        octal_str++;
        size--;
    }
    return output;
}

struct fileNode *get_node_by_path(const char *path)
{
    // return root for "/"
    if (strcmp(path, "/") == 0)
        return root;

    // skip '/'
    if (path[0] == '/')
        path++;

    // tokenize path, start from root
    char *path_copy = strdup(path);
    char *token = strtok(path_copy, "/");
    struct fileNode *cur = root;

    // traverse the path til child->name match token
    while (token != NULL)
    {
        struct fileNode *child = cur->children;
        int found = 0;
        while (child != NULL)
        {
            // compare child name with token
            if (strcmp(child->name, token) == 0)
            {
                cur = child;
                found = 1;
                break;
            }
            child = child->next;
        }
        if (!found)
        {
            free(path_copy);
            return NULL;
        }
        cur = child;
        token = strtok(NULL, "/");
    }
    free(path_copy);
    return cur;
}

struct fileNode *create_node(const char *name)
{
    // create memory and init
    struct fileNode *node = (struct fileNode *)malloc(sizeof(struct fileNode));
    memset(node, 0, sizeof(struct fileNode));
    // set name
    strncpy(node->name, name, 255);
    return node;
}

// ======= Tar Parsing Function =======
void parse_tar_file()
{
    tar_fd = open("test.tar", O_RDONLY);
    if (tar_fd == -1)
    {
        perror("Failed to open test.tar");
        exit(1);
    }

    // create root node
    root = create_node("");
    root->st.st_mode = S_IFDIR | 0444;

    struct header_posix_ustar header; // Use the specific struct
    long cur_offset = 0;

    while (1)
    {
        // read header block (512 bytes)
        ssize_t bytes_read = read(tar_fd, &header, 512);
        if (bytes_read < 512)
            break;
        if (header.name[0] == '\0')
            break;

        cur_offset += 512;
        long size = octal_to_long(header.size, 12);
        int mode = octal_to_long(header.mode, 8);
        long mtime = octal_to_long(header.mtime, 12);

        // path file too long -> ustar tears them into prefix + name
        char full_path[256];
        if (header.prefix[0] != '\0')
        {
            // prefix / name -> full path
            snprintf(full_path, sizeof(full_path), "%s/%s", header.prefix, header.name);
        }
        else
        {
            snprintf(full_path, sizeof(full_path), "%s", header.name);
        }

        // tokenize full path
        char *path_copy = strdup(full_path);
        char *token = strtok(path_copy, "/");
        struct fileNode *cur = root;

        // traverse or create nodes along the path
        while (token != NULL)
        {
            char *next_token = strtok(NULL, "/");
            int leaf_node = (next_token == NULL) ? 1 : 0;

            struct fileNode *child = cur->children;
            struct fileNode *prev = NULL;
            int found = 0;

            while (child != NULL)
            {
                if (strcmp(child->name, token) == 0)
                {
                    found = 1;
                    break;
                }
                prev = child;
                child = child->next;
            }

            if (!found)
            {
                struct fileNode *new_node = create_node(token);

                if (prev == NULL)
                    cur->children = new_node;
                else
                    prev->next = new_node;

                child = new_node;

                // if it is an intermediate node, set default dir stats
                if (!leaf_node)
                {
                    child->st.st_mode = S_IFDIR | 0755;
                }
            }

            // files and folders that are leaves
            if (leaf_node)
            {
                child->st.st_size = size;
                child->st.st_mtime = mtime;
                child->st.st_uid = octal_to_long(header.uid, 8);
                child->st.st_gid = octal_to_long(header.gid, 8);

                // get target type, dir/file/symlink, set to their original mode
                if (header.typeflag[0] == '5') // dir
                {
                    child->st.st_mode = S_IFDIR | mode;
                }
                else if (header.typeflag[0] == '2') // symlink
                {
                    child->st.st_mode = S_IFLNK | mode;
                    strncpy(child->link_target, header.linkname, 100);
                }
                else // regular file
                {
                    child->st.st_mode = S_IFREG | mode;
                    // set content offset for reading file data later
                    child->content_offset = cur_offset;
                }
            }

            // iterate to child level
            cur = child;
            token = next_token;
        }
        free(path_copy);

        long to_next_header = (size + 511) / 512 * 512;
        lseek(tar_fd, to_next_header, SEEK_CUR);
        cur_offset += to_next_header;
    }
}

// ======= FUSE Operation Implementations =======
// use filler(filename) to fill buffer with format
int my_readdir(const char *path, void *buffer, fuse_fill_dir_t filler, off_t offset, struct fuse_file_info *fi)
{
    struct fileNode *dir_node = get_node_by_path(path);
    if (dir_node == NULL || !S_ISDIR(dir_node->st.st_mode))
    {
        return -ENOENT;
    }

    // add . .. entries
    filler(buffer, ".", NULL, 0);
    filler(buffer, "..", NULL, 0);

    struct fileNode *child = dir_node->children;
    while (child != NULL)
    {
        filler(buffer, child->name, NULL, 0);
        child = child->next;
    }
    return 0;
}

// get file node and copy stat info
int my_getattr(const char *path, struct stat *st)
{
    struct fileNode *node = get_node_by_path(path);
    if (node == NULL)
    {
        return -ENOENT;
    }
    *st = node->st;
    return 0;
}

// read file content from tar at content_offset + offset
int my_read(const char *path, char *buffer, size_t size, off_t offset, struct fuse_file_info *fi)
{
    (void)fi;
    struct fileNode *node = get_node_by_path(path);
    if (node == NULL || !S_ISREG(node->st.st_mode))
    {
        return -ENOENT;
    }
    if (offset >= node->st.st_size)
    {
        return 0;
    }
    if (offset + size > node->st.st_size)
    {
        size = node->st.st_size - offset;
    }

    lseek(tar_fd, node->content_offset + offset, SEEK_SET);
    ssize_t bytes_read = read(tar_fd, buffer, size);
    if (bytes_read < 0)
    {
        return -EIO;
    }
    return bytes_read;
}

// get real path of symlink into buffer
int my_readlink(const char *path, char *buffer, size_t size)
{
    struct fileNode *node = get_node_by_path(path);
    if (node == NULL || !S_ISLNK(node->st.st_mode))
    {
        return -ENOENT;
    }

    // Use standard strncpy logic
    strncpy(buffer, node->link_target, size - 1);
    buffer[size - 1] = '\0';
    return 0;
}

static struct fuse_operations op;
int main(int argc, char *argv[])
{
    parse_tar_file();
    memset(&op, 0, sizeof(op));
    op.getattr = my_getattr;
    op.readdir = my_readdir;
    op.read = my_read;
    op.readlink = my_readlink;
    return fuse_main(argc, argv, &op, NULL);
}