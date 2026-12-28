# Layout pre-check

Do this on paper **before** writing coordinates into code, and again after any change.

## 1. List every element

`name | type | centre X | centre Y | left-right | top-bottom`

- Jack: centre +/- 12. Knob: centre +/- half its diameter.
- Label: text centre is `pos + size / 2`. Width is about `characters x font size x 0.7` in the Rack fonts
  (242 real labels measured 0.33 to 0.69; short words with M, W or O are the widest). Height is the font size. Confirm it in Rack.

## 2. Edges

- Left >= 0 and right <= panel width, ideally with 3 px to spare; component centres 15 px or more from the sides.
- Controls end above Y = 330. White-area jacks and labels stay between 330 and 380.

## 3. Overlap

Two boxes A and B overlap when all four are true:

```
A.left < B.right   and   A.right > B.left
A.top  < B.bottom  and   A.bottom > B.top
```

Test every label against every component, every label against its neighbours, and every component against its neighbours.
For repeating blocks also test the last element of one block against the first of the next.

## 4. Report

```
Edges:                PASS / FAIL + list
Label on component:   PASS / FAIL + list
Component spacing:    PASS / FAIL + list
Label on label:       PASS / FAIL + list
Repeating block gap:  ... px
```

Move elements and repeat until all pass. Then look at the real panel in Rack: these numbers do not judge whether it looks good.
