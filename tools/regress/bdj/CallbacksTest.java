// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The end of an application of the disc while its callbacks run: what they have to do is done, and one that waits for
// what cannot come any more does not hold the disc. The three queues, their thread group and BDJXletContext.release()
// are those of the patched reader (callbacks_test.py); the rest of the context is not here.
package org.videolan;

import java.util.concurrent.atomic.AtomicInteger;

public final class CallbacksTest {
    private static int checks = 0, failed = 0;

    private static void check(String what, boolean ok) {
        ++checks;
        if (!ok) {
            ++failed;
            System.out.println("FAIL: " + what);
        }
    }

    /** An action that takes so long, or that waits for something of its application. */
    private static class Work extends BDJAction {
        Work(int ms, Object wanted, AtomicInteger begun, AtomicInteger ended) {
            this.ms = ms;
            this.wanted = wanted;
            this.begun = begun;
            this.ended = ended;
        }

        protected void doAction() {
            begun.incrementAndGet();
            try {
                if (wanted != null) {
                    synchronized (wanted) {
                        wanted.wait();
                    }
                }
                Thread.sleep(ms);
                ended.incrementAndGet();
            } catch (InterruptedException e) {
                // an application's own way to end
            }
        }

        private final int ms;
        private final Object wanted;
        private final AtomicInteger begun, ended;
    }

    private static boolean put(BDJXletContext context, int queue, BDJAction action) {
        return queue == 0 ? context.putCallback(action) : queue == 1 ? context.putUserEvent(action) :
            context.putMediaCallback(action);
    }

    private static long release(BDJXletContext context) {
        long start = System.nanoTime();
        context.release();
        return (System.nanoTime() - start) / 1000000;
    }

    /** Whether somebody that waits for the end of that action goes on. */
    private static boolean goesOn(final BDJAction action) throws InterruptedException {
        Thread t = new Thread() {
            public void run() {
                action.waitEnd();
            }
        };
        t.setDaemon(true);
        t.start();
        t.join(500);
        return !t.isAlive();
    }

    public static void main(String[] args) throws Exception {
        {
            // what is queued is done, however the three queues are filled
            BDJXletContext context = new BDJXletContext("ends");
            AtomicInteger begun = new AtomicInteger(), ended = new AtomicInteger();
            for (int i = 0; i < 24; ++i)
                put(context, i % 3, new Work(25, null, begun, ended));
            long ms = release(context);
            check("what is queued is done: " + ended.get(), ended.get() == 24);
            check("and no longer than it takes: " + ms, ms >= 150 && ms < 1500);
            check("nothing is taken afterwards", !put(context, 0, new Work(0, null, begun, ended)));
            check("no thread is left", context.threads() == 0);
        }
        for (int stuck = 1; stuck < 8; ++stuck) {
            // one, two or the three queues wait for another thread of the application, that waits too
            String at = " (queues " + stuck + ")";
            BDJXletContext context = new BDJXletContext("waits " + stuck);
            Object never = new Object();
            Thread other = context.start(new Work(0, never, new AtomicInteger(), new AtomicInteger()));
            AtomicInteger begun = new AtomicInteger(), ended = new AtomicInteger(), good = new AtomicInteger();
            BDJAction[] after = new BDJAction[3];
            int waiting = 0;
            for (int q = 0; q < 3; ++q) {
                boolean waits = (stuck & 1 << q) != 0;
                put(context, q, new Work(0, waits ? never : null, waits ? begun : good, ended));
                put(context, q, after[q] = new Work(20, null, waits ? begun : good, ended));
                waiting += waits ? 1 : 0;
            }
            Thread.sleep(50);
            if (stuck == 7) // (that the caller is interrupted does not cut their time)
                Thread.currentThread().interrupt();
            long ms = release(context);
            check("they have their time, all of them together: " + ms + at, ms >= 1900 && ms < 3200);
            check("the queues that do not wait are done" + at, good.get() == 2 * (3 - waiting));
            check("what had not begun in the others does not begin" + at, begun.get() == waiting);
            for (int q = 0; q < 3; ++q)
                check("nobody waits for it " + q + at, goesOn(after[q]));
            check("no thread is left" + at, context.threads() == 0 && !other.isAlive());
        }
        {
            // an application that ends itself from one of its callbacks: its queue goes on with it
            final BDJActionQueue one = BDJActionQueue.create("one"), two = BDJActionQueue.create("two");
            final AtomicInteger ended = new AtomicInteger();
            final long[] ms = new long[1];
            BDJAction self = new BDJAction() {
                protected void doAction() {
                    long start = System.nanoTime();
                    if (BDJActionQueue.shutdown(new BDJActionQueue[] { one, two }, 2000))
                        ended.incrementAndGet();
                    ms[0] = (System.nanoTime() - start) / 1000000;
                }
            };
            two.put(new Work(100, null, new AtomicInteger(), ended));
            one.put(self);
            self.waitEnd();
            check("a queue does not wait for itself, and does for the others: " + ms[0],
                  ended.get() == 2 && ms[0] >= 50 && ms[0] < 1000);
        }
        {
            BDJActionQueue one = BDJActionQueue.create("one");
            AtomicInteger ended = new AtomicInteger();
            one.put(new Work(100, null, new AtomicInteger(), ended));
            Thread.currentThread().interrupt();
            boolean done = BDJActionQueue.shutdown(new BDJActionQueue[] { one }, 2000);
            check("a caller that is interrupted waits, and is told", Thread.interrupted() && done && ended.get() == 1);
        }
        System.out.println("CALLBACKS " + (failed == 0 ? "PASSED" : "FAILED") + ": " + checks + " checks, " + failed + " failed");
        System.exit(failed == 0 ? 0 : 1);
    }
}
