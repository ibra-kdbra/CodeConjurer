unit 100 500
unit 500 500
select 1
go 900 500
step 60
expect-state 1 moving
rest
expect 1 900 500 0
expect 2 500 500 0
print
