#include "main.h"

int _sqrt_helper(int n, int i);

/**
 * _sqrt_helper - searches for the natural square root of n
 * @n: the number
 * @i: the current candidate
 *
 * Return: the natural square root, or -1 if none
 */
int _sqrt_helper(int n, int i)
{
	if ((long)i * i > n)
		return (-1);
	if (i * i == n)
		return (i);
	return (_sqrt_helper(n, i + 1));
}

/**
 * _sqrt_recursion - returns the natural square root of a number
 * @n: the number
 *
 * Return: the natural square root, or -1 if none
 */
int _sqrt_recursion(int n)
{
	if (n < 0)
		return (-1);
	return (_sqrt_helper(n, 0));
}
