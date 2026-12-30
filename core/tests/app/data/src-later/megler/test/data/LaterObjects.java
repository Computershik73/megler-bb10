package megler.test.data;

/**
 * java.lang.Object's methods called through an interface that does not declare them: `future.toString()` as Java's compilers since 18 write it (invokeinterface, where one before
 * wrote a call of Object's). ART 9 kept the method it had found for the first class in a record that every class with nothing in that place of its table shares, and gave it to the
 * next: Play Store ended in the toString() of another future's class on a BlackBerry Leap (artvm/mg_artvm.c, object_calls_not_kept).
 */
final class LaterObjects {
    private LaterObjects() {}

    static String text(Named n) {
        return n.toString();
    }

    static int hash(Named n) {
        return n.hashCode();
    }

    static boolean same(Named n, Object other) {
        return n.equals(other);
    }
}
