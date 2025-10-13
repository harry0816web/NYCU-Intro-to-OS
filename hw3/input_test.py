import random

def generate_input(num, int_max, filename="input.txt"):
    with open(filename, "w") as f:
        f.write(f"{num}\n")  # First line: number count
        numbers = [str(random.randint(0, int_max)- 10000) for _ in range(num)]
        f.write(" ".join(numbers) + "\n")  # Second line: numbers



if __name__ == "__main__":
    num = 100000       # Change this to the number of random integers you want
    int_max = 100000  # Change this to the max integer value
    generate_input(num, int_max)
    print(f"Generated {num} random numbers in '{int_max}' range in input.txt")

    
