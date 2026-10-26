// Required: assignment to identifiers, member chains, and indexed member chains.
Int value = 1;
value = value + 1;
value += 2;
value -= 1;
value *= 3;
value /= 2;
object.member = value;
items[0] = value;
items[0].member = value;
object.child.value += 1;
