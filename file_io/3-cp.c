#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>

#define BUF_SIZE 1024

/**
 * close_fd - closes a file descriptor or exits with code 100
 * @fd: the file descriptor to close
 */
void close_fd(int fd)
{
	if (close(fd) == -1)
	{
		dprintf(STDERR_FILENO, "Error: Can't close fd %d\n", fd);
		exit(100);
	}
}

/**
 * fail - prints an error message, closes fds and exits
 * @code: exit code (98 for read errors, 99 for write errors)
 * @name: name of the file to print in the message
 * @from: source file descriptor (-1 if not opened)
 * @to: destination file descriptor (-1 if not opened)
 */
void fail(int code, char *name, int from, int to)
{
	if (code == 98)
		dprintf(STDERR_FILENO, "Error: Can't read from file %s\n", name);
	else
		dprintf(STDERR_FILENO, "Error: Can't write to %s\n", name);
	if (from != -1)
		close_fd(from);
	if (to != -1)
		close_fd(to);
	exit(code);
}

/**
 * main - copies the content of a file to another file
 * @argc: number of arguments
 * @argv: array of arguments
 *
 * Return: 0 on success
 */
int main(int argc, char *argv[])
{
	int from, to;
	ssize_t r, w;
	char buf[BUF_SIZE];

	if (argc != 3)
	{
		dprintf(STDERR_FILENO, "Usage: cp file_from file_to\n");
		exit(97);
	}
	from = open(argv[1], O_RDONLY);
	if (from == -1)
		fail(98, argv[1], -1, -1);
	to = open(argv[2], O_CREAT | O_WRONLY | O_TRUNC, 0664);
	if (to == -1)
		fail(99, argv[2], from, -1);
	while ((r = read(from, buf, BUF_SIZE)) > 0)
	{
		w = write(to, buf, r);
		if (w == -1 || w != r)
			fail(99, argv[2], from, to);
	}
	if (r == -1)
		fail(98, argv[1], from, to);
	close_fd(from);
	close_fd(to);
	return (0);
}
