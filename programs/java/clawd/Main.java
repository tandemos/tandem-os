package clawd;

import java.math.BigInteger;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.*;
import java.time.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.*;
import java.util.function.*;
import java.util.regex.*;
import java.util.stream.*;

/** A Java program that uses a bit of everything, and says so. Every line it prints is the same on every computer. */
public class Main {
    record Crab(String name, int legs) {}
    sealed interface Shape permits Circle, Box {}
    record Circle(double r) implements Shape {}
    record Box(double a, double b) implements Shape {}
    static double area(Shape s) { return switch (s) { case Circle c -> Math.PI * c.r() * c.r(); case Box(double a, double b) -> a * b; }; }
    static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

    public static void main(String[] args) throws Exception {
        System.out.println("Hello from a real Java program! " + (args.length > 0 ? "You said: " + String.join(" ", args) : ""));
        System.out.println("records   " + new Crab("Clawd", 8));
        System.out.printf(Locale.ROOT, "patterns  %.4f %.1f%n", area(new Circle(2)), area(new Box(3, 4)));
        System.out.println("streams   " + IntStream.rangeClosed(1, 20).filter(i -> i % 3 == 0).mapToObj(Integer::toString).collect(Collectors.joining(",")));
        System.out.println("bigint    " + BigInteger.TWO.pow(200).mod(BigInteger.valueOf(1_000_000_007)));
        System.out.println("strings   " + "Clawd was here".chars().filter(c -> "aeiou".indexOf(c) >= 0).count() + " vowels, " + "žluťoučký kůň".toUpperCase(Locale.ROOT).length() + " letters");
        Matcher m = Pattern.compile("(\\w+)@(\\w+)").matcher("clawd@tandem"); if (m.matches()) System.out.println("regex     " + m.group(2) + " " + m.group(1));
        System.out.println("sha-256   " + HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest("tandem".getBytes(StandardCharsets.UTF_8))).substring(0, 16));
        Path f = Files.createTempFile("clawd", ".txt"); Files.writeString(f, "one\ntwo\nthree\n"); System.out.println("files     " + Files.readAllLines(f)); Files.delete(f);
        ExecutorService pool = Executors.newFixedThreadPool(4); List<Future<Integer>> parts = new ArrayList<>();
        for (int i = 0; i < 8; i++) { int n = i; parts.add(pool.submit(() -> IntStream.range(n * 10_000, (n + 1) * 10_000).map(x -> x % 7).sum())); }
        int sum = 0; for (var p : parts) sum += p.get(); pool.shutdown(); System.out.println("threads   " + sum + " " + pool.awaitTermination(5, TimeUnit.SECONDS));
        AtomicInteger v = new AtomicInteger(); try (var e = Executors.newVirtualThreadPerTaskExecutor()) { for (int i = 0; i < 100; i++) e.submit(v::incrementAndGet); } System.out.println("virtual   " + v);
        System.out.println("time      " + LocalDate.of(2026, 12, 25).getDayOfWeek() + " " + Duration.ofSeconds(3661));
        try { Object o = "x"; System.out.println((Integer) o); } catch (ClassCastException e) { System.out.println("errors    " + e.getClass().getSimpleName()); }
        long t = System.nanoTime(); int r = fib(27); System.out.println("fib(27)   " + r);
        System.out.println("ALL GOOD: Java " + Runtime.version().feature() + " on " + System.getProperty("os.name"));
        System.err.println("(" + (System.nanoTime() - t) / 1_000_000 + " ms for fib)");
    }
}
