#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <sstream>
#include <thread>
#include <atomic>
#include <iomanip>
#include <chrono>
#include <cstdint>
#include <algorithm>
#include <limits>

using namespace std;

using u64 = uint64_t;

const unsigned int THREADS =
    max(1u, thread::hardware_concurrency());


// ============================================================
// DATA
// ============================================================

struct Item
{
    double weight;
    double value;
    double ratio;
};


// ============================================================
// THREAD RESULT
// ============================================================

struct Result
{
    double value = 0.0;
    double weight = 0.0;
    u64 permutation = 0;
};

struct SharedBest
{
    atomic<unsigned int> bestIndex{
        numeric_limits<unsigned int>::max()
    };
};


// ============================================================
// MAIN SEARCH
// ============================================================

void forLoop(
    u64 begin,
    u64 end,
    unsigned int itemCount,
    unsigned int permutLen,
    unsigned int deviation,
    unsigned int j,
    unsigned int windowStart,
    unsigned int windowEnd,

    double fixedWeight,
    double fixedValue,

    double maxWeight,
    const vector<Item>& data,

    unsigned int threadId,
    SharedBest& sharedBest,
    vector<Result>& results)
{
    Result local;

    for (u64 r = begin; r < end; ++r)
    {
        double totalWeight = fixedWeight;
        double totalValue  = fixedValue;

        for (unsigned int i = windowStart;
             i < windowEnd;
             ++i)
        {
            const int k =
                static_cast<int>(i)
                - static_cast<int>(j)
                + static_cast<int>(deviation)
                + 1;

            bool selected = false;

            if (r != ((1ULL << permutLen) - 1))
            {
                selected =
                    ((r >> (permutLen - k)) & 1ULL) != 0;
            }

            if (selected)
            {
                totalWeight += data[i].weight;
                totalValue  += data[i].value;
            }
        }


        // ----------------------------------------------------
        // CAPACITY CHECK
        // ----------------------------------------------------

        if (totalWeight <= maxWeight &&
            totalValue > local.value)
        {
            local.value      = totalValue;
            local.weight     = totalWeight;
            local.permutation = r;
        }
    }

    results[threadId] = local;


    // --------------------------------------------------------
    // GLOBAL ATOMIC BEST
    // --------------------------------------------------------

    unsigned int expected =
        sharedBest.bestIndex.load(memory_order_acquire);

    while (true)
    {
        bool better = false;

        if (expected ==
            numeric_limits<unsigned int>::max())
        {
            better = true;
        }
        else
        {
            better =
                local.value >
                results[expected].value;
        }

        if (!better)
            break;

        if (sharedBest.bestIndex.compare_exchange_weak(
                expected,
                threadId,
                memory_order_acq_rel,
                memory_order_acquire))
        {
            break;
        }
    }
}


// ============================================================
// MULTI THREAD
// ============================================================

Result multiThread(
    unsigned int itemCount,
    unsigned int permutLen,
    unsigned int deviation,
    unsigned int j,
    unsigned int windowStart,
    unsigned int windowEnd,

    double fixedWeight,
    double fixedValue,

    double maxWeight,
    const vector<Item>& data)
{

    const u64 permutation =
        (1ULL << permutLen) - 1ULL;

    const u64 count =
        permutation + 1ULL;

    const unsigned int threadCount =
        static_cast<unsigned int>(
            min<u64>(THREADS, count)
        );


    const u64 block =
        (count + threadCount - 1) /
        threadCount;


    vector<Result> results(threadCount);

    SharedBest sharedBest;

    vector<thread> threads;
    threads.reserve(threadCount);


    // --------------------------------------------------------
    // THREADS
    // --------------------------------------------------------

    for (unsigned int t = 0;
         t < threadCount;
         ++t)
    {
        const u64 begin =
            static_cast<u64>(t) * block;

        if (begin >= count)
            break;

        const u64 end =
            min(begin + block, count);


        threads.emplace_back(
            forLoop,

            begin,
            end,

            itemCount,
            permutLen,
            deviation,
            j,
            windowStart,
            windowEnd,

            fixedWeight,
            fixedValue,

            maxWeight,
            cref(data),

            t,
            ref(sharedBest),
            ref(results)
        );
    }


    // --------------------------------------------------------
    // JOIN
    // --------------------------------------------------------

    for (auto& t : threads)
        t.join();


    // --------------------------------------------------------
    // GLOBAL BEST
    // --------------------------------------------------------

    const unsigned int bestIndex =
        sharedBest.bestIndex.load(
            memory_order_acquire);


    if (bestIndex !=
        numeric_limits<unsigned int>::max())
    {
        return results[bestIndex];
    }


    return Result{};
}


// ============================================================
// MAIN
// ============================================================

int main()
{
    // --------------------------------------------------------
    // DATA.TXT READ
    // --------------------------------------------------------

    vector<Item> data;

    string line;
    string word;

    ifstream file("data.txt");

    if (!file)
    {
        cerr << "Could not open data.txt\n";
        return 1;
    }


    while (getline(file, line))
    {
        if (line.empty())
            continue;

        stringstream str(line);

        vector<string> row;

        while (getline(str, word, ','))
            row.push_back(word);

        if (row.size() < 2)
            continue;

        const double weight =
            stod(row[0]);

        const double value =
            stod(row[1]);

        data.push_back({
            weight,
            value,
            value / weight
        });
    }

    file.close();


    const unsigned int itemCount =
        static_cast<unsigned int>(data.size());


    if (itemCount == 0)
    {
        cerr << "No items found.\n";
        return 1;
    }
    
    // --------------------------------------------------------
    // SORT
    // --------------------------------------------------------
    sort(
        data.begin(),
        data.end(),
        [](const Item& a, const Item& b)
        {
            if (a.ratio != b.ratio)
                return a.ratio > b.ratio;

            return a.weight > b.weight;
        }
    );

    constexpr unsigned int permutLen = 32;

    static_assert(
        permutLen > 0 &&
        permutLen <= 63,
        "permutLen must be between 1 and 63."
    );


    constexpr unsigned int deviation =
        permutLen / 2;


    if (permutLen % 2 != 0)
    {
        cerr
            << "permutLen should be even.\n";

        return 1;
    }


    // --------------------------------------------------------
    // CAPACITY
    // --------------------------------------------------------

    double maxWeight;

    cout
        << "What is your maximum capacity?\n";

    cin >> maxWeight;


    // --------------------------------------------------------
    // GREEDY BASE SOLUTION
    // --------------------------------------------------------

    vector<unsigned char> baseSolution(
        itemCount,
        0
    );


    double greedyWeight = 0.0;

    unsigned int j = 0;


    for (unsigned int i = 0;
         i < itemCount;
         ++i)
    {
        if (greedyWeight > maxWeight)
        {
            baseSolution[i] = 0;
        }
        else
        {
            greedyWeight += data[i].weight;

            baseSolution[i] = 1;

            j = i;
        }
    }


    // --------------------------------------------------------
    // SEARCH WINDOW
    // --------------------------------------------------------

    const int rawWindowStart =
        static_cast<int>(j)
        - static_cast<int>(deviation);


    const int rawWindowEnd =
        static_cast<int>(j)
        + static_cast<int>(deviation);


    const unsigned int windowStart =
        static_cast<unsigned int>(
            max(0, rawWindowStart)
        );


    const unsigned int windowEnd =
        static_cast<unsigned int>(
            min(
                static_cast<int>(itemCount),
                rawWindowEnd
            )
        );


    // --------------------------------------------------------
    // TOP BEST
    // --------------------------------------------------------

    double fixedWeight = 0.0;
    double fixedValue  = 0.0;


    for (unsigned int i = 0;
         i < windowStart;
         ++i)
    {
        if (baseSolution[i])
        {
            fixedWeight += data[i].weight;
            fixedValue  += data[i].value;
        }
    }


    // --------------------------------------------------------
    // SEARCH
    // --------------------------------------------------------

    cout
        << "\nItems: "
        << itemCount
        << '\n';

    cout
        << "Permutation window: "
        << permutLen
        << " items\n";

    cout
        << "Window: ["
        << windowStart
        << ", "
        << windowEnd
        << ")\n";


    auto startTime =
        chrono::steady_clock::now();


    Result best =
        multiThread(
            itemCount,
            permutLen,
            deviation,
            j,
            windowStart,
            windowEnd,

            fixedWeight,
            fixedValue,

            maxWeight,
            data
        );


    auto elapsed =
        chrono::duration<double>(
            chrono::steady_clock::now()
            - startTime
        );

    vector<unsigned char> bestSolution =
        baseSolution;


    const u64 permutation =
        (1ULL << permutLen) - 1ULL;


    for (unsigned int i = windowStart;
         i < windowEnd;
         ++i)
    {
        const int k =
            static_cast<int>(i)
            - static_cast<int>(j)
            + static_cast<int>(deviation)
            + 1;

        if (best.permutation == permutation)
        {
            bestSolution[i] = 0;
        }
        else
        {
            bestSolution[i] =
                static_cast<unsigned char>(
                    (best.permutation >>
                     (permutLen - k)) & 1ULL
                );
        }
    }

    double endWeight = 0.0;
    double maxValue  = 0.0;


    cout
        << "\nItems list:\n";

	unsigned int t = 0;
    for (unsigned int i = 0;
         i < itemCount;
         ++i)
    {
        if (bestSolution[i])
        {
            endWeight += data[i].weight;
            maxValue  += data[i].value;

			t++;
            cout
                << data[i].weight
                << " "
                << data[i].value
                << '\n';
        }
    }


    // --------------------------------------------------------
    // OUTPUT
    // --------------------------------------------------------
	cout << fixed << setprecision(0);
    cout
        << "\nTotal weight will be: "
        << endWeight
        << '\n';


    cout
        << "Total value will be: "
        << maxValue
        << '\n';


    cout
        << "Time elapsed: "
        << fixed
        << setprecision(3)
        << elapsed.count()
        << " seconds\n";


    cout
        << "Item count: "
        << t
        << '\n';

    return 0;
}
